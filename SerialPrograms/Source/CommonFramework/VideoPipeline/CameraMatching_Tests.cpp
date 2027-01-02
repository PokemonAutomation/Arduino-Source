/*  Camera Matching Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <optional>
#include <string>
#include <vector>
#include "Common/Cpp/Json/JsonValue.h"
#include "Common/Cpp/TestRunners/UnitTest.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/VideoPipeline/Sources/VideoSource_Camera.h"
#include "CameraMatching.h"
#include "CameraMatching_Tests.h"

namespace PokemonAutomation{

namespace{


const std::vector<CameraInfo> DEVICES{
    {"0", "NexiGo N660P FHD Webcam"},
    {"1", "MiraBox Video Capture"},
};
const std::vector<CameraInfo> TWINS{
    {"0", "Capture Card"},
    {"1", "Capture Card"},
    {"2", "Webcam"},
};


class MatchTest : public UnitTest{
public:
    MatchTest(
        const char* name,
        std::vector<CameraInfo> devices, CameraInfo saved,
        CameraMatchType type, size_t index
    )
        : UnitTest(std::string("CameraMatching - ") + name)
        , m_devices(std::move(devices))
        , m_saved(std::move(saved))
        , m_type(type)
        , m_index(index)
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        CameraMatch got = match_camera(m_devices, m_saved);
        if (got.type != m_type){
            return "Wrong match type: " + std::to_string((int)got.type);
        }
        bool has_index = m_type == CameraMatchType::ID || m_type == CameraMatchType::DESCRIPTION;
        if (has_index && got.index != m_index){
            return "Wrong index: " + std::to_string(got.index);
        }
        return true;
    }

private:
    std::vector<CameraInfo> m_devices;
    CameraInfo m_saved;
    CameraMatchType m_type;
    size_t m_index;
};


//  Records what is logged.
class LogRecorder : public Logger{
public:
    using Logger::log;
    virtual void log(const std::string& msg, Color, LogLevel) override{
        text += msg + "\n";
    }
    std::string text;
};

//  A camera that is not in the list is reported as not found, but an ambiguous one is not.
class ResolveLogTest : public UnitTest{
public:
    ResolveLogTest()
        : UnitTest("CameraMatching - Resolve_Reports_Not_Found_Only_When_Not_Found")
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        LogRecorder missing;
        if (resolve_camera(missing, DEVICES, CameraInfo("7", "Nothing"))){
            return "A missing camera should not start.";
        }
        if (missing.text.find("Camera not found: 7") == std::string::npos){
            return "A missing camera should be reported: " + missing.text;
        }

        LogRecorder ambiguous;
        if (resolve_camera(ambiguous, TWINS, CameraInfo("2", "Capture Card"))){
            return "An ambiguous camera should not start.";
        }
        if (ambiguous.text.find("not found") != std::string::npos){
            return "An ambiguous camera is not missing: " + ambiguous.text;
        }
        return true;
    }
};

class EqualTest : public UnitTest{
public:
    EqualTest(const char* name, CameraInfo a, CameraInfo b, bool expected)
        : UnitTest(std::string("CameraInfo - ") + name)
        , m_a(std::move(a))
        , m_b(std::move(b))
        , m_expected(expected)
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        if ((m_a == m_b) != m_expected){
            return "Wrong result for a == b.";
        }
        if ((m_b == m_a) != m_expected){
            return "Wrong result for b == a.";
        }
        return true;
    }

private:
    CameraInfo m_a;
    CameraInfo m_b;
    bool m_expected;
};


//  Loads `json` into a descriptor and checks what it holds.
class LoadTest : public UnitTest{
public:
    LoadTest(const char* name, std::string json, std::string id, std::string description)
        : UnitTest(std::string("VideoSourceDescriptor_Camera - ") + name)
        , m_json(std::move(json))
        , m_id(std::move(id))
        , m_description(std::move(description))
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        std::shared_ptr<const VideoSourceDescriptor_Camera> ptr =
            VideoSourceDescriptor_Camera::from_json(parse_json(m_json));
        const VideoSourceDescriptor_Camera& descriptor = *ptr;
        if (descriptor.camera().device_name() != m_id){
            return "Wrong ID: \"" + descriptor.camera().device_name() + "\"";
        }
        if (descriptor.camera().description() != m_description){
            return "Wrong description: \"" + descriptor.camera().description() + "\"";
        }
        return true;
    }

private:
    std::string m_json;
    std::string m_id;
    std::string m_description;
};

class JsonRoundTripTest : public UnitTest{
public:
    JsonRoundTripTest()
        : UnitTest("VideoSourceDescriptor_Camera - Json_Object_Round_Trips")
    {}
    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        VideoSourceDescriptor_Camera original(CameraInfo("1", "MiraBox Video Capture"));
        JsonValue json = original.to_json();
        if (json.to_object() == nullptr){
            return "A camera with a description should save as an object.";
        }
        std::shared_ptr<const VideoSourceDescriptor_Camera> ptr =
            VideoSourceDescriptor_Camera::from_json(json);
        const VideoSourceDescriptor_Camera& loaded = *ptr;
        if (loaded.camera().device_name() != "1"){
            return "Wrong ID: \"" + loaded.camera().device_name() + "\"";
        }
        if (loaded.camera().description() != "MiraBox Video Capture"){
            return "Wrong description: \"" + loaded.camera().description() + "\"";
        }
        return true;
    }
};

class JsonPlainStringTest : public UnitTest{
public:
    JsonPlainStringTest()
        : UnitTest("VideoSourceDescriptor_Camera - Json_No_Description_Saves_As_String")
    {}
    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        VideoSourceDescriptor_Camera descriptor{CameraInfo("/dev/video0")};
        JsonValue json = descriptor.to_json();
        const std::string* str = json.to_string();
        if (str == nullptr){
            return "A camera without a description should save as a string.";
        }
        if (*str != "/dev/video0"){
            return "Wrong string: \"" + *str + "\"";
        }
        return true;
    }
};


}


void add_tests_CameraMatching(UnitTestDatabase& database){
    using Type = CameraMatchType;
    database.add<MatchTest>("Id_Hit", DEVICES, CameraInfo("1", "MiraBox Video Capture"), Type::ID, 1);
    database.add<MatchTest>("Id_Hit_No_Description", DEVICES, CameraInfo("0"), Type::ID, 0);
    database.add<MatchTest>("Id_Miss_No_Description", DEVICES, CameraInfo("/dev/video0"), Type::NOT_FOUND, 0);
    database.add<MatchTest>("Description_Beats_Stale_Id", DEVICES, CameraInfo("0", "MiraBox Video Capture"), Type::DESCRIPTION, 1);
    database.add<MatchTest>("Description_Unique_Id_Shifted", DEVICES, CameraInfo("7", "MiraBox Video Capture"), Type::DESCRIPTION, 1);
    database.add<MatchTest>("Renamed_Device_Falls_Back_To_Id", DEVICES, CameraInfo("1", "Old Name"), Type::ID, 1);
    database.add<MatchTest>("Unknown_Description_And_Id", DEVICES, CameraInfo("7", "Nothing"), Type::NOT_FOUND, 0);
    database.add<MatchTest>("Twins_Id_Disambiguates", TWINS, CameraInfo("1", "Capture Card"), Type::ID, 1);
    database.add<MatchTest>("Twins_Ambiguous", TWINS, CameraInfo("7", "Capture Card"), Type::AMBIGUOUS, 0);
    database.add<MatchTest>("Twins_Ambiguous_Other_Device_Has_Id", TWINS, CameraInfo("2", "Capture Card"), Type::AMBIGUOUS, 0);
    database.add<MatchTest>("Empty_List", std::vector<CameraInfo>(), CameraInfo("0", "Webcam"), Type::NOT_FOUND, 0);
    database.add<MatchTest>("Empty_Saved_Camera", DEVICES, CameraInfo(), Type::NOT_FOUND, 0);


    database.add<ResolveLogTest>();

    database.add<EqualTest>("Equal_Same_Id_And_Description", CameraInfo("1", "A"), CameraInfo("1", "A"), true);
    database.add<EqualTest>("Not_Equal_Other_Description", CameraInfo("1", "A"), CameraInfo("1", "B"), false);
    database.add<EqualTest>("Equal_Without_Description", CameraInfo("1"), CameraInfo("1", "B"), true);

    database.add<LoadTest>("Json_String_Loads", "\"/dev/video0\"", "/dev/video0", "");
    database.add<LoadTest>("Json_Object_Without_Name_Loads", "{\"ID\": \"1\"}", "1", "");
    database.add<JsonRoundTripTest>();
    database.add<JsonPlainStringTest>();
}



}
