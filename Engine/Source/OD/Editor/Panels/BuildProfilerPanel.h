#pragma once
#include "OD/Editor/EditorPanel.h"
#include <array>
#include <cstdint>
#include <vector>

namespace OD{

class OD_API BuildProfilerPanel: public EditorPanel{
public:
    BuildProfilerPanel();
    void OnGui() override;

private:
    struct Step{
        std::string output;
        std::vector<std::string> outputs;
        std::string comparisonKey;
        std::string target;
        std::string kind;
        int64_t start = 0;
        int64_t end = 0;
        int64_t Duration() const { return end - start; }
    };

    struct Build{
        std::vector<Step> steps;
        int64_t elapsed = 0;
        int64_t total = 0;
        size_t compilationCount = 0;
    };

    void LoadLog();
    static bool ReadLog(const std::string& path, std::vector<Build>& result, std::string& error, std::string* snapshot = nullptr);
    static size_t LatestCompilation(const std::vector<Build>& history);
    void SaveBaseline();
    void LoadBaseline();
    void DrawComparison(const Build& current);
    void DrawSteps(const std::vector<const Step*>& steps);
    void DrawTargets(const std::vector<const Step*>& steps);

    std::vector<Build> builds;
    std::vector<Build> baselineBuilds;
    std::string logSnapshot;
    std::string loadedLogPath;
    std::string baselinePath;
    std::array<char, 2048> logPath{};
    std::array<char, 256> search{};
    std::string status;
    std::string baselineStatus;
    size_t selectedBuild = 0;
    size_t selectedBaseline = 0;
    int comparisonOrder = 0;
    bool initialized = false;
    bool compileOnly = true;
};

}
