#include "BuildProfilerPanel.h"
#include "OD/Platform/Platform.h"
#include <imgui/imgui.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string_view>
#include <unordered_map>

namespace OD{
namespace{

bool ParseMilliseconds(std::string_view field, int64_t& value){
    auto result = std::from_chars(field.data(), field.data() + field.size(), value);
    return result.ec == std::errc{} && result.ptr == field.data() + field.size() && value >= 0;
}

std::string StepKind(const std::string& output){
    const auto extension = std::filesystem::path(output).extension().string();
    if(extension == ".obj" || extension == ".o" || extension == ".pch") return "Compile";
    if(extension == ".exe" || extension == ".dll" || extension == ".lib" ||
       extension == ".a" || extension == ".so" || extension == ".dylib") return "Link";
    return "Other";
}

std::string StepTarget(const std::string& output){
    std::string path = output;
    std::replace(path.begin(), path.end(), '\\', '/');
    const auto marker = path.rfind("CMakeFiles/");
    if(marker != std::string::npos){
        const auto begin = marker + std::string_view("CMakeFiles/").size();
        const auto end = path.find(".dir/", begin);
        if(end != std::string::npos) return path.substr(begin, end - begin);
    }
    return "Other build steps";
}

std::string NormalizeOutput(std::string path){
    std::replace(path.begin(), path.end(), '\\', '/');
    path = std::filesystem::path(path).lexically_normal().generic_string();
    return path;
}

void DrawDifference(int64_t before, int64_t after){
    const auto delta = after - before;
    const ImVec4 color = delta < 0 ? ImVec4(0.35f, 0.87f, 0.48f, 1) :
                         delta > 0 ? ImVec4(1.0f, 0.47f, 0.47f, 1) : ImGui::GetStyleColorVec4(ImGuiCol_Text);
    if(before > 0){
        ImGui::TextColored(color, "%+.3f s (%+.1f%%)", delta / 1000.0, 100.0 * delta / before);
    } else {
        ImGui::TextColored(color, "%+.3f s", delta / 1000.0);
    }
}

template<size_t N>
void SetText(std::array<char, N>& buffer, const std::string& text){
    const auto count = std::min(text.size(), buffer.size() - 1);
    std::copy_n(text.data(), count, buffer.data());
    buffer[count] = '\0';
}

std::string DefaultLogPath(){
    std::error_code error;
    auto path = std::filesystem::current_path(error);
    if(!error){
        auto directory = path;
        while(!directory.empty()){
            auto candidate = directory / "build" / ".ninja_log";
            if(std::filesystem::is_regular_file(candidate, error)) return candidate.string();
            auto parent = directory.parent_path();
            if(parent == directory) break;
            directory = parent;
        }
        // The editor normally runs with the project's Content directory as cwd.
        return (path.parent_path() / "build" / ".ninja_log").string();
    }
    return "build/.ninja_log";
}

}

BuildProfilerPanel::BuildProfilerPanel(){
    name = "Build Profiler";
    show = false;
}

void BuildProfilerPanel::LoadLog(){
    if(!ReadLog(logPath.data(), builds, status, &logSnapshot)) return;
    loadedLogPath = logPath.data();
    selectedBuild = LatestCompilation(builds);
}

size_t BuildProfilerPanel::LatestCompilation(const std::vector<Build>& history){
    for(size_t i = history.size(); i > 0; --i){
        if(history[i - 1].compilationCount != 0) return i - 1;
    }
    return history.empty() ? 0 : history.size() - 1;
}

bool BuildProfilerPanel::ReadLog(const std::string& path, std::vector<Build>& result, std::string& error, std::string* snapshot){
    std::ifstream file(path, std::ios::binary);
    if(!file){
        error = "Cannot open the Ninja log. Select .ninja_log from your build directory.";
        return false;
    }
    std::string contents((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::istringstream stream(contents);
    std::string line;
    if(!std::getline(stream, line)){
        error = "The Ninja log is empty.";
        return false;
    }
    if(!line.empty() && line.back() == '\r') line.pop_back();
    if(line != "# ninja log v5" && line != "# ninja log v6" && line != "# ninja log v7"){
        error = "Unsupported Ninja log format.";
        return false;
    }

    std::vector<Build> loaded;
    Build build;
    std::unordered_map<std::string, size_t> commands;
    int64_t previousEnd = -1;
    auto finishBuild = [&](){
        if(build.steps.empty()) return;
        for(auto& step: build.steps){
            build.total += step.Duration();
            if(step.kind == "Compile") ++build.compilationCount;
            // Sort normalized output paths so the identity of a command is
            // independent of the order of its outputs in the log.
            for(auto& output: step.outputs) output = NormalizeOutput(output);
            std::sort(step.outputs.begin(), step.outputs.end());
            step.outputs.erase(std::unique(step.outputs.begin(), step.outputs.end()), step.outputs.end());
            for(const auto& output: step.outputs) step.comparisonKey += output + '\n';
        }
        std::sort(build.steps.begin(), build.steps.end(), [](const Step& a, const Step& b){
            return a.Duration() > b.Duration();
        });
        loaded.push_back(std::move(build));
        build = Build{};
        commands.clear();
    };

    while(std::getline(stream, line)){
        if(!line.empty() && line.back() == '\r') line.pop_back();
        std::array<std::string_view, 5> fields;
        std::string_view remaining(line);
        bool valid = true;
        for(size_t i = 0; i < fields.size() - 1; ++i){
            const auto tab = remaining.find('\t');
            if(tab == std::string_view::npos){ valid = false; break; }
            fields[i] = remaining.substr(0, tab);
            remaining.remove_prefix(tab + 1);
        }
        if(!valid) continue;
        fields.back() = remaining;

        int64_t start = 0, end = 0;
        if(!ParseMilliseconds(fields[0], start) || !ParseMilliseconds(fields[1], end) || end < start) continue;

        // Ninja measures times relative to each invocation. A decrease in
        // completion time marks the next recorded invocation.
        if(end < previousEnd) finishBuild();
        previousEnd = end;
        build.elapsed = std::max(build.elapsed, end);

        // A single command can produce multiple outputs (e.g. a DLL and LIB).
        // Count the command once so aggregate durations are not inflated.
        std::string key = std::string(fields[4]) + ':' + std::to_string(start) + ':' + std::to_string(end);
        auto found = commands.find(key);
        if(found != commands.end()){
            auto& step = build.steps[found->second];
            step.output += ", " + std::string(fields[3]);
            step.outputs.emplace_back(fields[3]);
            continue;
        }

        Step step;
        step.output = std::string(fields[3]);
        step.outputs.push_back(step.output);
        step.kind = StepKind(step.output);
        step.target = StepTarget(step.output);
        step.start = start;
        step.end = end;
        commands.emplace(std::move(key), build.steps.size());
        build.steps.push_back(std::move(step));
    }
    finishBuild();
    if(loaded.empty()){
        error = "The Ninja log contains no build steps.";
        return false;
    }

    result = std::move(loaded);
    if(snapshot) *snapshot = std::move(contents);
    error.clear();
    return true;
}

void BuildProfilerPanel::SaveBaseline(){
    if(builds.empty() || logSnapshot.empty()) return;
    auto path = Platform::SaveFile("*.ninja_log");
    if(path.empty()) return;
    if(std::filesystem::path(path).extension() != ".ninja_log" &&
       std::filesystem::path(path).filename() != ".ninja_log") path += ".ninja_log";

    std::error_code error;
    auto destination = std::filesystem::weakly_canonical(path, error);
    if(error){
        baselineStatus = "Invalid baseline backup path.";
        return;
    }
    auto source = std::filesystem::weakly_canonical(loadedLogPath, error);
    if(destination == source || std::filesystem::equivalent(path, loadedLogPath, error)){
        baselineStatus = "Choose a different filename from the active Ninja log.";
        return;
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if(!file){
        baselineStatus = "Could not create the baseline backup.";
        return;
    }
    file.write(logSnapshot.data(), static_cast<std::streamsize>(logSnapshot.size()));
    file.close();
    if(!file){
        baselineStatus = "Failed to write the baseline backup.";
        return;
    }
    baselineBuilds = builds;
    selectedBaseline = selectedBuild;
    baselinePath = path;
    baselineStatus = "Baseline backup saved.";
}

void BuildProfilerPanel::LoadBaseline(){
    auto path = Platform::OpenFile("*.ninja_log");
    if(path.empty()) return;
    if(!ReadLog(path, baselineBuilds, baselineStatus)) return;
    selectedBaseline = LatestCompilation(baselineBuilds);
    baselinePath = path;
    baselineStatus.clear();
}

void BuildProfilerPanel::DrawSteps(const std::vector<const Step*>& steps){
    const auto maximum = steps.empty() ? 1 : std::max<int64_t>(1, steps.front()->Duration());
    if(ImGui::BeginTable("BuildSteps", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable |
                         ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV)){
        ImGui::TableSetupColumn("Time (s)", ImGuiTableColumnFlags_WidthFixed, 90);
        ImGui::TableSetupColumn("Cost", ImGuiTableColumnFlags_WidthFixed, 120);
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 75);
        ImGui::TableSetupColumn("Output", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(steps.size()));
        while(clipper.Step()){
            for(int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i){
                const auto& step = *steps[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%.3f", step.Duration() / 1000.0);
                ImGui::TableNextColumn();
                ImGui::ProgressBar(static_cast<float>(step.Duration()) / maximum, ImVec2(-1, 0), "");
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(step.kind.c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(step.output.c_str());
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s", step.output.c_str());
            }
        }
        ImGui::EndTable();
    }
}

void BuildProfilerPanel::DrawTargets(const std::vector<const Step*>& steps){
    struct Target{
        std::string name;
        std::vector<const Step*> steps;
        int64_t duration = 0;
    };
    std::map<std::string, Target> grouped;
    for(const auto* step: steps){
        auto& target = grouped[step->target];
        target.name = step->target;
        target.steps.push_back(step);
        target.duration += step->Duration();
    }
    std::vector<const Target*> targets;
    for(const auto& entry: grouped) targets.push_back(&entry.second);
    std::sort(targets.begin(), targets.end(), [](const Target* a, const Target* b){
        return a->duration > b->duration;
    });

    ImGui::BeginChild("BuildTargets", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);
    for(const auto* target: targets){
        if(ImGui::TreeNode(target->name.c_str(), "%s  |  %.3f s  (%zu steps)",
                           target->name.c_str(), target->duration / 1000.0, target->steps.size())){
            for(const auto* step: target->steps){
                ImGui::Text("%8.3f s  %s", step->Duration() / 1000.0, step->output.c_str());
            }
            ImGui::TreePop();
        }
    }
    ImGui::EndChild();
}

void BuildProfilerPanel::DrawComparison(const Build& current){
    if(baselineBuilds.empty()){
        ImGui::TextWrapped("Save a baseline or load a Ninja log backup to compare build times.");
        return;
    }

    auto label = [&](size_t index){
        return std::string("Build ") + std::to_string(index + 1) + " | " +
               std::to_string(baselineBuilds[index].compilationCount) + " compilations";
    };
    if(ImGui::BeginCombo("Baseline build", label(selectedBaseline).c_str())){
        for(size_t i = baselineBuilds.size(); i > 0; --i){
            const auto index = i - 1;
            if(ImGui::Selectable(label(index).c_str(), index == selectedBaseline)) selectedBaseline = index;
        }
        ImGui::EndCombo();
    }
    const auto& baseline = baselineBuilds[selectedBaseline];
    ImGui::Text("Elapsed: %.3f s -> %.3f s", baseline.elapsed / 1000.0, current.elapsed / 1000.0);
    ImGui::SameLine();
    DrawDifference(baseline.elapsed, current.elapsed);
    ImGui::Text("Total task time: %.3f s -> %.3f s", baseline.total / 1000.0, current.total / 1000.0);
    ImGui::SameLine();
    DrawDifference(baseline.total, current.total);

    struct Difference{
        const Step* before = nullptr;
        const Step* after = nullptr;
        int64_t Delta() const { return after->Duration() - before->Duration(); }
        const Step& Display() const { return after ? *after : *before; }
    };

    // Compare outputs rather than command hashes: changing a compiler flag or
    // switching between clang-cl and MSVC changes the command hash.
    std::map<std::string, Difference> differences;
    for(const auto& step: baseline.steps){
        if(!compileOnly || step.kind == "Compile") differences[step.comparisonKey].before = &step;
    }
    for(const auto& step: current.steps){
        if(!compileOnly || step.kind == "Compile") differences[step.comparisonKey].after = &step;
    }

    int64_t matchedBefore = 0, matchedAfter = 0;
    size_t matchedCount = 0, newCount = 0, missingCount = 0;
    std::vector<const Difference*> rows;
    for(const auto& entry: differences){
        const auto& difference = entry.second;
        if(difference.before && difference.after){
            matchedBefore += difference.before->Duration();
            matchedAfter += difference.after->Duration();
            ++matchedCount;
        } else if(difference.after){
            ++newCount;
        } else {
            ++missingCount;
        }
        const auto& step = difference.Display();
        if(step.output.find(search.data()) == std::string::npos && step.target.find(search.data()) == std::string::npos) continue;
        rows.push_back(&difference);
    }

    ImGui::Text("Matched: %zu  |  Current only: %zu  |  Baseline only: %zu", matchedCount, newCount, missingCount);
    ImGui::Text("Matched task time: %.3f s -> %.3f s", matchedBefore / 1000.0, matchedAfter / 1000.0);
    ImGui::SameLine();
    DrawDifference(matchedBefore, matchedAfter);
    if(newCount || missingCount){
        ImGui::TextWrapped("The builds contain different tasks. Compare matching tasks for an equivalent workload.");
    }

    const char* orders[] = {"Largest change", "Biggest slowdown", "Biggest speedup", "Current duration"};
    ImGui::Combo("Sort by", &comparisonOrder, orders, IM_ARRAYSIZE(orders));
    std::sort(rows.begin(), rows.end(), [&](const Difference* a, const Difference* b){
        const bool aMatched = a->before && a->after;
        const bool bMatched = b->before && b->after;
        if(aMatched != bMatched) return aMatched;
        if(!aMatched) return a->Display().Duration() > b->Display().Duration();
        if(comparisonOrder == 1) return a->Delta() > b->Delta();
        if(comparisonOrder == 2) return a->Delta() < b->Delta();
        if(comparisonOrder == 3) return a->after->Duration() > b->after->Duration();
        return std::abs(a->Delta()) > std::abs(b->Delta());
    });

    if(ImGui::BeginTable("BuildComparison", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable |
                         ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV)){
        ImGui::TableSetupColumn("Baseline (s)", ImGuiTableColumnFlags_WidthFixed, 105);
        ImGui::TableSetupColumn("Current (s)", ImGuiTableColumnFlags_WidthFixed, 105);
        ImGui::TableSetupColumn("Change", ImGuiTableColumnFlags_WidthFixed, 180);
        ImGui::TableSetupColumn("Output", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(rows.size()));
        while(clipper.Step()){
            for(int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i){
                const auto& row = *rows[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if(row.before) ImGui::Text("%.3f", row.before->Duration() / 1000.0);
                else ImGui::TextUnformatted("--");
                ImGui::TableNextColumn();
                if(row.after) ImGui::Text("%.3f", row.after->Duration() / 1000.0);
                else ImGui::TextUnformatted("--");
                ImGui::TableNextColumn();
                if(row.before && row.after) DrawDifference(row.before->Duration(), row.after->Duration());
                else ImGui::TextUnformatted(row.after ? "Current only" : "Baseline only");
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(row.Display().output.c_str());
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s", row.Display().output.c_str());
            }
        }
        ImGui::EndTable();
    }
}

void BuildProfilerPanel::OnGui(){
    if(!ImGui::Begin("Build Profiler", &show)){
        ImGui::End();
        return;
    }
    if(!initialized){
        initialized = true;
        SetText(logPath, DefaultLogPath());
        LoadLog();
    }

    ImGui::SetNextItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x - 160.0f));
    bool load = ImGui::InputText("##NinjaLog", logPath.data(), logPath.size(), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if(ImGui::Button("Browse")){
        auto path = Platform::OpenFile("*.ninja_log");
        if(!path.empty()){
            SetText(logPath, path);
            load = true;
        }
    }
    ImGui::SameLine();
    if(ImGui::Button("Reload") || load) LoadLog();
    if(!status.empty()) ImGui::TextWrapped("%s", status.c_str());

    ImGui::BeginDisabled(builds.empty());
    if(ImGui::Button("Save baseline backup")) SaveBaseline();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if(ImGui::Button("Load baseline backup")) LoadBaseline();
    if(!baselineBuilds.empty()){
        ImGui::SameLine();
        if(ImGui::Button("Clear baseline")){
            baselineBuilds.clear();
            baselinePath.clear();
            baselineStatus.clear();
        }
        ImGui::TextWrapped("Baseline: %s", baselinePath.c_str());
    }
    if(!baselineStatus.empty()) ImGui::TextWrapped("%s", baselineStatus.c_str());

    if(!builds.empty()){
        auto label = [&](size_t index){
            const auto& build = builds[index];
            return std::string("Build ") + std::to_string(index + 1) + " | " +
                   std::to_string(build.compilationCount) + " compilations" +
                   (index == builds.size() - 1 ? " (latest)" : "");
        };
        if(ImGui::BeginCombo("Recorded build", label(selectedBuild).c_str())){
            for(size_t i = builds.size(); i > 0; --i){
                const auto index = i - 1;
                if(ImGui::Selectable(label(index).c_str(), index == selectedBuild)) selectedBuild = index;
            }
            ImGui::EndCombo();
        }
        const auto& build = builds[selectedBuild];
        ImGui::Text("Elapsed: %.3f s  |  Total task time: %.3f s  |  Steps: %zu",
                    build.elapsed / 1000.0, build.total / 1000.0, build.steps.size());
        if(build.compilationCount == 0) ImGui::TextUnformatted("No files were recompiled in this build.");

        ImGui::Checkbox("Compilation only", &compileOnly);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##BuildSearch", "Filter target or output path", search.data(), search.size());
        std::vector<const Step*> steps;
        for(const auto& step: build.steps){
            if(compileOnly && step.kind != "Compile") continue;
            if(step.output.find(search.data()) == std::string::npos && step.target.find(search.data()) == std::string::npos) continue;
            steps.push_back(&step);
        }
        if(ImGui::BeginTabBar("BuildViews")){
            if(ImGui::BeginTabItem("Slowest steps")){
                DrawSteps(steps);
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem("Targets")){
                DrawTargets(steps);
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem("Compare")){
                DrawComparison(build);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
}

}
