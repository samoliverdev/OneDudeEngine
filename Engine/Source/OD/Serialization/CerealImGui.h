#pragma once
#include "OD/Defines.h"
#include "OD/Scene/Scene.h"
#include "OD/Core/ImGui.h"
#include "OD/Core/Color.h"
#include "OD/Core/Resource.h"
#include <map>
#include <string>
#include <magic_enum/magic_enum.hpp>
#include <utility>
#include <type_traits>
#include <array>
#include <vector>
#include <memory>
#include <optional>
#include "SerializationBase.h"

namespace cereal {
    
// Keep the public namespace and legacy named-field interface compatible
// with existing serializers without including or inheriting from cereal.
template<class T> class NameValuePair;
class ImGuiArchive;

template <typename, typename = void>
struct has_ongui : std::false_type {};

template <typename T>
struct has_ongui<T, std::void_t<
    decltype(std::declval<T&>().OnGui(std::declval<ImGuiArchive&>()))
>> : std::true_type {};

template <typename T>
constexpr bool has_ongui_v = has_ongui<T>::value;

class ImGuiArchive{
public:
    using is_loading = std::true_type;
    using is_saving = std::false_type;
    class Options{
    public:
        
        Options(){}
        ~Options(){}
        
        Options(float _min, float _max, float _stepAmt  ) : mMin(_min), mMax(_max), mStepAmt(_stepAmt){
            mHasMinMax = true;
        }
        
        bool hasMinMax(){ return mHasMinMax; }
        float getMin() { return mMin; }
        float getMax() { return mMax; }

        Options& setMinMax(float _min, float _max){
            mMin = _min;
            mMax = _max;
            mHasMinMax = true;
            return *this;
        }
        Options& useMinMax(bool b){
            mHasMinMax = false;
            return *this;
        }

        float getStep(){ return mStepAmt; }
        
        Options& setStep( float amt ){
            mStepAmt = amt;
            return *this;
        }
        
        Options& setSpacing(float spacing){
            mSpacing = spacing;
            mHasSpacing = true;
            return *this;
        }
        
        float getSpacing(){ return mSpacing; }
        bool hasSpacing(){ return mHasSpacing; }

        bool isColor = false;
        bool colorHDR = false;
         
    private:

        float mSpacing = 0;
        bool mHasSpacing = false;

        float mStepAmt = 0.1;
        
        float mMin = 0;
        float mMax = 10.0;
        bool mHasMinMax = false;
        
    };
    
    ImGuiArchive() = default;

    template<class... T>
    ImGuiArchive& operator()(T&&... values){
        (Visit(values), ...);
        return *this;
    }

    int test = 20; //if constexpr (std::is_same_v<Archive, cereal::ImGuiArchive>){
    
    template <class T>
    void draw(std::string name, T& value){
        //elementCount = 0;
        elementCount += 1;
        
        if(name == ""){
            name = std::to_string(elementCount);
        }
        
        auto opt = mElementOptions[name];
        
        if(opt.hasSpacing()){
            ImGui::Dummy({0, opt.getSpacing()});
        }
        
        DrawUI(name.c_str(), value, opt);
    }
    
    void setOption(const std::string& elementName, Options option){
        mElementOptions[elementName] = option;
    }

    inline void CleanOptions(){
        mElementOptions.clear();
    }
private:

    template<class T, class = void>
    struct HasSerialize : std::false_type {};

    template<class T>
    struct HasSerialize<T, std::void_t<decltype(std::declval<T&>().serialize(std::declval<ImGuiArchive&>()))>> : std::true_type {};

    template<class T, class = void>
    struct HasLoad : std::false_type {};

    template<class T>
    struct HasLoad<T, std::void_t<decltype(std::declval<T&>().load(std::declval<ImGuiArchive&>()))>> : std::true_type {};

    template<class T, class = void>
    struct HasFreeSerialize : std::false_type {};

    template<class T>
    struct HasFreeSerialize<T, std::void_t<decltype(serialize(std::declval<ImGuiArchive&>(), std::declval<T&>()))>> : std::true_type {};

    template<class T>
    static constexpr bool HasObjectSerializer = HasSerialize<T>::value || HasLoad<T>::value || HasFreeSerialize<T>::value;

    template<class T>
    void SerializeObject(T& value){
        if constexpr(HasSerialize<T>::value){
            value.serialize(*this);
        } else if constexpr(HasFreeSerialize<T>::value){
            serialize(*this, value);
        } else if constexpr(HasLoad<T>::value){
            value.load(*this);
        } else {
            ImGui::TextUnformatted("No inspector available");
        }
    }

    template<class T>
    void Visit(T& value){
        if constexpr(HasObjectSerializer<T>){
            SerializeObject(value);
        } else {
            draw("", value);
        }
    }

    template<class T>
    void Visit(NameValuePair<T>& field){
        draw(field.name, field.value);
    }

    //template<class T, std::enable_if_t<!std::is_enum<T>{}> * = nullptr>
    template<class T, typename = std::enable_if_t<!std::is_enum_v<T>>>
    void DrawUI(const char* name, T& value, Options opt = Options()){
        /*elementCount += 1;

        ImGui::PushID(elementCount);

        if(ImGui::TreeNodeEx(name, ImGuiTreeNodeFlags_DefaultOpen)){
            //ar(value);
            (*this)(value);
            ImGui::TreePop();
        }

        ImGui::PopID();*/

        elementCount += 1;
        ImGui::PushID(elementCount);

        if constexpr (has_ongui_v<T>) {
            // If the struct has its own OnGui()
            if (ImGui::TreeNodeEx(name)) {
                value.OnGui(*this);  
                ImGui::TreePop();
            }
        } else {
            // Default serialization fallback
            if (ImGui::TreeNodeEx(name)) {
                SerializeObject(value);
                ImGui::TreePop();
            }
        }

        ImGui::PopID();
    }

    template<class T>
    void DrawUI(const char* name, OD::ResourceRefSerialize<T>& value, Options opt = Options()){
        std::string s(name);
        ImGui::DrawAsset<T>(s, value.asset);
    }

    template<class T>
    void DrawUI(const char* name, OD::ResourceVectorRefSerialize<T>& value, Options opt = Options()){
        if(ImGui::TreeNodeEx(name)){
            int index = 0;
            for(auto& asset: value.assets){
                ImGui::PushID(elementCount++);
                std::string name = "["+std::to_string(index)+"]";
                ImGui::DrawAsset<T>(std::string(name), asset);
                //ImGui::DrawMaterialAsset(name, mesh.materialsOverride[index], mesh.model->materials[index]);
                index += 1;
                ImGui::PopID();
            }

            ImGui::PushID(elementCount++);
            if(ImGui::Button("+")){
                value.assets.push_back({});
            }
            ImGui::SameLine();
            if(ImGui::Button("-") && value.assets.size() > 0){
                value.assets.pop_back();
            }
            ImGui::PopID();

            ImGui::TreePop();
        }
    }

    template<class T, std::enable_if_t<std::is_base_of<OD::Resource, T>{}> * = nullptr>
    void DrawUI(const char* name, OD::Ref<T>& value, Options opt = Options()){
        ImGui::DrawAsset<T>(std::string(name), value);
    }

    template<class T, std::enable_if_t<!std::is_base_of<OD::Resource, T>{}> * = nullptr>
    void DrawUI(const char* name, OD::Ref<T>& value, Options opt = Options()){
        if(value == nullptr){
            ImGui::Text("Null");
            return;    
        }
        
        DrawUI(name, *value, opt);
    }

    template <class T>
    void DrawUI(const char* name, std::vector<T>& vector, Options opt = Options()){
        int removeIndex = -1;

        if(ImGui::TreeNodeEx(name)){
            int i = 0;
            for(auto &&value : vector){
                std::string _name = std::to_string(i);

                if constexpr(std::is_same_v<T, bool>){
                    bool checked = value;
                    DrawUI(_name.c_str(), checked);
                    value = checked;
                } else {
                    DrawUI(_name.c_str(), value);
                }

                ImGui::PushID(elementCount++);
                ImGui::SameLine();
                if(ImGui::Button("-")){
                    removeIndex = i;
                }
                ImGui::PopID();

                i++;
            }

            ImGui::TreePop();
        }

        if(removeIndex != -1){
            vector.erase(vector.begin() + removeIndex);
        }

        ImGui::PushID(elementCount++);
        if (ImGui::Button("+")) {
            vector.push_back({});
        }
        ImGui::PopID();
    }

    template<class T, size_t N>
    void DrawUI(const char* name, std::array<T, N>& values, Options opt = Options()){
        if(ImGui::TreeNodeEx(name)){
            for(size_t i = 0; i < N; ++i){
                ImGui::PushID(elementCount++);
                DrawUI(std::to_string(i).c_str(), values[i], opt);
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
    }

    void DrawUI(const char* name, unsigned int& value, Options opt = Options()){
        ImGui::DragScalar(name, ImGuiDataType_U32, &value, opt.getStep());
    }

    void DrawUI(const char* name, double& value, Options opt = Options()){
        ImGui::DragScalar(name, ImGuiDataType_Double, &value, opt.getStep());
    }

    void DrawUI(const char * name, entt::entity& value, Options opt = Options()){
        //ImGui::DragInt(name, &value, opt.getStep());
        ImGui::DragScalar(name, ImGuiDataType_U32, &value, opt.getStep());
    }

    void DrawUI(const char * name, uint16_t& value, Options opt = Options()){
        ImGui::DragScalar(name, ImGuiDataType_U16, &value, opt.getStep());
    }
    
    void DrawUI(const char * name, int& value, Options opt = Options()){
        if(opt.hasMinMax()){
            ImGui::DragInt(name, &value, opt.getStep(), opt.getMin(), opt.getMax());
        } else {
            ImGui::DragInt(name, &value, opt.getStep());
        }
    }
    
    void DrawUI(const char * name, float& value, Options opt = Options()){
        if(opt.hasMinMax()){
            ImGui::DragFloat(name, &value, opt.getStep(), opt.getMin(), opt.getMax());
            //ImGui::SliderFloat(name, &value, opt.getMin(), opt.getMax());
        } else {
            ImGui::DragFloat(name, &value, opt.getStep());
        }
        
    }
    
    void DrawUI(const char* name, bool& value, Options opt = Options()){
        ImGui::Checkbox(name, &value);
    }
    
    void DrawUI(const char* name, std::string& value, Options opt = Options()){
        std::vector<char> charData(value.begin(), value.end());
        charData.resize(1000);
        
        if(ImGui::InputText(name, &charData[0], charData.size())){
            value = std::string(charData.data() );
        } 
    }

    void DrawUI(const char* name, glm::vec2& value, Options opt = Options()){
        if(opt.hasMinMax()){
            ImGui::DragFloat2(name, &value[0], opt.getStep(), opt.getMin(), opt.getMax() );
        } else {
            ImGui::DragFloat2(name, &value[0], opt.getStep());
        }
    }
    
    void DrawUI(const char* name, glm::vec3& value, Options opt = Options()){
        if(opt.hasMinMax()){
            ImGui::DragFloat3(name, &value[0], opt.getStep(), opt.getMin(), opt.getMax() );
        } else {
            ImGui::DragFloat3(name, &value[0], opt.getStep());
        }
    }
    
    void DrawUI(const char* name, glm::vec4& value, Options opt = Options()){
        if(opt.hasMinMax()){
            ImGui::DragFloat4(name, &value[0], opt.getStep(), opt.getMin(), opt.getMax() );
        } else {
            if(opt.isColor){
                ImGui::ColorEdit4(name, &value[0]);
            } else {
                ImGui::DragFloat4(name, &value[0], opt.getStep());
            }
        }
    }

    void DrawUI(const char* name, glm::quat& value, Options opt = Options()){
        glm::vec3 euler = glm::eulerAngles(value);
        if(ImGui::DragFloat3(name, &euler[0], opt.getStep())){
            value = glm::quat(euler);
        }
    }

    void DrawUI(const char* name, OD::Color& value, Options opt = Options()){
        ImGui::ColorEdit4(name, &value.r, opt.colorHDR ? ImGuiColorEditFlags_HDR : ImGuiColorEditFlags_None);
    }
    
    void DrawUI(const char* label, OD::LayerMask& value, Options opt = Options()){
        auto& layerNames = OD::GetGlobalSceneData().layerNames; // Retrieve global layer names
        if (layerNames.empty()) return;

        int totalLayers = layerNames.size();
        int selectedCount = 0;
        std::string selectedLayerName;

        // Count selected layers & track the first one
        for (int i = 0; i < totalLayers; i++) {
            int v = (1 << i);
            if (value.mask & v) {
                selectedCount++;
                selectedLayerName = layerNames[i]; // Store the last selected layer name
            }
        }

        // Determine what to display on the button
        std::string selectedLayersText;
        if (selectedCount == 0) {
            selectedLayersText = "Nothing";
        } else if (selectedCount == totalLayers) {
            selectedLayersText = "Everything";
        } else if (selectedCount == 1) {
            selectedLayersText = selectedLayerName;
        } else {
            selectedLayersText = "Mixed";
        }

        ImGui::TextUnformatted(label);
        ImGui::SameLine();

        // Dropdown button
        if (ImGui::Button(selectedLayersText.c_str())) {
            ImGui::OpenPopup(label);
        }

        // Dropdown popup
        if (ImGui::BeginPopup(label)) {
            bool allSelected = (selectedCount == totalLayers);
            bool noneSelected = (selectedCount == 0);

            // Shortcut checkboxes
            if (ImGui::Checkbox("Everything", &allSelected)) {
                value.mask = allSelected ? ((1 << totalLayers) - 1) : 0; // Set all or none
                //ImGui::CloseCurrentPopup();
            }
            if (ImGui::Checkbox("Nothing", &noneSelected)) {
                value.mask = 0; // Clear all
                //ImGui::CloseCurrentPopup();
            }

            // Layer checkboxes (disabled if Everything/Nothing was selected)
            bool disableOtherChecks = allSelected || noneSelected;
            for (int i = 0; i < totalLayers; i++) {
                int v = (1 << i);
                bool selected = (value.mask & v) != 0;
                if (ImGui::Checkbox(layerNames[i].c_str(), &selected)){
                    if (selected)
                        value.mask |= v;  // Add layer
                    else
                        value.mask &= ~v; // Remove layer
                }
            }

            ImGui::EndPopup();
        }
    }

    template <class E, std::enable_if_t<std::is_enum<E>{}> * = nullptr>
    void DrawUI(std::string name, E& e, Options opt = Options()){
        ImGui::PushID(elementCount++);

        static std::unique_ptr<std::vector<std::string>> enumNames{};
        if (!enumNames) {
            enumNames = std::make_unique<std::vector<std::string>>();
            auto vals = magic_enum::enum_names<E>();
            for (auto &v : vals) {
                enumNames->push_back({v.begin(), v.end()});
            }
        }

        std::string currentItem = std::string(magic_enum::enum_name(e));

        /*ImGui::Text("%s", name.c_str());*/
        if(ImGui::BeginCombo(/*"##enum_combo"*/ name.c_str(), currentItem.c_str())){
            for (int n = 0; n < enumNames->size(); n++) {
                bool is_selected = (currentItem == enumNames->at(n));
                if (ImGui::Selectable(enumNames->at(n).c_str(), is_selected)) {
                    currentItem = enumNames->at(n);
                    std::optional<E> getter = magic_enum::enum_cast<E>(currentItem);
                    if(getter.has_value()) {
                        e = getter.value();
                    }
                }
                if(is_selected) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
    }
    
    int elementCount = 0;
    std::map<std::string, Options> mElementOptions;
};

template<class T>
void ArchiveDumpField(ImGuiArchive& archive, T&& value){
    archive(std::forward<T>(value));
}

template<class Name, class T>
void ArchiveDumpField(ImGuiArchive& archive, Name&& name, T&& value){
    archive.draw(std::forward<Name>(name), value);
}

}
