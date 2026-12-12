#include "OD/pch.h"
#include "Serialization.h"
#include "Ultis/CameraMovement.h"
#include "Ultis/Ultis.h"
#include <OD/Scene/SceneManager.h>
#include "OD/Scene/SceneManagerRegistration.h"
#include <OD/Core/Application.h>
#include <OD/Editor/Editor.h>
#include <cereal/cereal.hpp>
#include <cereal/types/unordered_map.hpp>
#include <cereal/types/memory.hpp>
#include <cereal/archives/binary.hpp>
#include <cereal/archives/portable_binary.hpp>
#include <cereal/archives/xml.hpp>
#include <cereal/archives/json.hpp>
#include <magic_enum/magic_enum.hpp>
using namespace OD;

struct ObjectTest{
    std::string a;
    int b;

    template<class Archive>
    void serialize(Archive& ar){
        ar(
            CEREAL_NVP(a), 
            CEREAL_NVP(b)
        );
    }
};

template<typename T>
struct TestRegisterComponent{
    TestRegisterComponent(const char* name){
        //SceneManager::Get().RegisterComponent<T>(name);
        SceneManager::Get().RegisterCoreComponent<T>(name);
    }
};

#define REGISTER_COMPONENT(component_name) inline static TestRegisterComponent<component_name> component_name_Reg = TestRegisterComponent<component_name>(#component_name)

struct ComponentTest_01{
    float speed;
    ObjectTest test;
    std::vector<ObjectTest> tests = {ObjectTest(), ObjectTest()};

    //inline static TestRegisterComponent<ComponentTest_01> registerTest = TestRegisterComponent<ComponentTest_01>("ComponentTest_01");
    
    //REGISTER_COMPONENT(ComponentTest_01);

    template<class Archive>
    void serialize(Archive& ar){
        ArchiveDump(ar, CEREAL_NVP(speed));
        ArchiveDump(ar, CEREAL_NVP(test));
        ArchiveDump(ar, CEREAL_NVP(tests));
    }
};

struct SphereShape{
    Vector3 center;
    float radius;

    template<class Archive>
    void serialize(Archive& ar){
        ar(
            CEREAL_NVP(center), 
            CEREAL_NVP(radius)
        );
    }
};

struct ComponentTest_02{
    float _float;
    int _int;
    std::string _string;
    Vector3 _vector3;
    Vector4 _Vector4;
    Quaternion _quaternion;

    Ref<Material> _material;

    SphereShape _object;
    std::vector<SphereShape> _list = {SphereShape(), SphereShape()};

    void OnCreate(Entity& e, Scene& scene){
        LogWarning("ComponentTest_02 OnCreate %s", scene.GetComponent<InfoComponent>(e).name.c_str());
    }
    
    template<class Archive>
    void serialize(Archive& ar){
        ArchiveDump(ar, CEREAL_NVP(_float));
        ArchiveDump(ar, CEREAL_NVP(_int));
        ArchiveDump(ar, CEREAL_NVP(_string));
        ArchiveDump(ar, CEREAL_NVP(_vector3));
        ArchiveDump(ar, CEREAL_NVP(_Vector4));
        ArchiveDump(ar, CEREAL_NVP(_quaternion));
        ArchiveDump(ar, CEREAL_NVP(_object));
        ArchiveDump(ar, CEREAL_NVP(_list));
    }
};

struct MyClass{
    enum class Type{A, B};

    int x, y, z;
    Type type;
    OD::Vector3 vec;

    template <class Archive>
    void serialize(Archive& ar){
        ar(x, y, z, type, vec);
    }
};

void SerializationSample::OnInit(){
    {
        std::ofstream os("out.cereal");
        cereal::JSONOutputArchive archive(os);

        MyClass myData = {0, 5, 10, MyClass::Type::B};
        int someInt = 996;
        double d = 3.13546546;
        archive(myData, someInt, d);
    }

    {
        std::stringstream os("out.cereal");
        cereal::JSONOutputArchive archive(os);

        MyClass myData = {0, 5, 10, MyClass::Type::B};
        int someInt = 996;
        double d = 3.13546546;
        archive(myData, someInt, d);

        LogWarning("%s", os.str().c_str());
    }

    {
        std::ifstream is("out.cereal");
        //std::stringstream is("out.cereal");
        cereal::JSONInputArchive archive(is);
        
        MyClass m1;
        int someInt;
        double d;

        archive(m1); // NVPs not strictly necessary when loading

        Assert(m1.type == MyClass::Type::B);
    }

    {   
        char header[10] = "Test";
        std::stringstream ss;
        
        ss.write(header, 10);
        cereal::BinaryOutputArchive archiveOut(ss);
        MyClass myData = {0, 5, 10, MyClass::Type::B};
        int someInt = 996;
        double d = 3.13546546;
        archiveOut(myData, someInt, d);
        //LogWarning("%s", ss.str().c_str());

        char inHeader[10];
        ss.seekg(0);
        ss.read(inHeader, 10);
        cereal::BinaryInputArchive archiveIn(ss);
        MyClass inMyData;
        int inSomeInt;
        double inD;
        archiveIn(inMyData, inSomeInt, inD);
        LogWarning("%s %d, %d %d", inHeader, inMyData.x, inMyData.y, inMyData.z);
        Assert(inMyData.type == MyClass::Type::B);
    }

    //SceneManager::Get().RegisterSystem<PhysicsSystem>("PhysicsSystem");
    //SceneManager::Get().RegisterSystem<StandRendererSystem>("StandRendererSystem");
    //SceneManager::Get().RegisterSystem<ScriptSystem>("ScriptSystem");
    SceneManager::Get().RegisterScript<CameraMovementScript>("CameraMovementScript");
    SceneManager::Get().RegisterScript<RotateScript>("RotateScript");

    //SceneManager::Get().RegisterComponent<ComponentTest_01>("ComponentTest_01");
    SceneManager::Get().RegisterCoreComponent<ComponentTest_02>("ComponentTest_02");

    scene = SceneManager::Get().NewScene();

    Entity e = scene->AddEntity("Test");
    scene->AddComponent<ComponentTest_01>(e);

    Entity e2 = scene->AddEntity("Test2");
    scene->AddComponent<ComponentTest_02>(e2);
    scene->AddComponent<ScriptComponent>(e2).AddScript<RotateScript>();

    Application::AddModule<Editor>();

    /*typedef Module* (*CreateInstanceFunc)();
    void* module = Platform::LoadDynamicLibrary("build/lib/Release/dynamic_module.dll");
    CreateInstanceFunc func = (CreateInstanceFunc)Platform::LoadDynamicFunction(module, "CreateInstance");
    Application::AddModule(func());*/
}

void SerializationSample::OnUpdate(float deltaTime){}
void SerializationSample::OnRender(float deltaTime){}
void SerializationSample::OnGUI(){}
void SerializationSample::OnResize(int width, int height){}
void SerializationSample::OnExit(){}
