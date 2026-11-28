/*  Unit Test
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_UnitTest_H
#define PokemonAutomation_UnitTest_H

#include <memory>
#include <string>
#include <type_traits>
#include "Common/Cpp/Logging/AbstractLogger.h"

namespace PokemonAutomation{

class CancellableScope;



//  The result a `UnitTest::run()` returns.
struct UnitTestResult{
    enum Result{
        PASSED,
        FAILED,
        SKIPPED,
        OOM,  //  The test ran out of memory.
    };
    Result result;
    std::string message;

    UnitTestResult(bool pass)
        : result(pass ? PASSED : FAILED)
    {}
    UnitTestResult(const char* p_message)
        : result(FAILED)
        , message(p_message)
    {}
    UnitTestResult(std::string p_message)
        : result(FAILED)
        , message(std::move(p_message))
    {}
    UnitTestResult(Result p_result, std::string p_message = "")
        : result(p_result)
        , message(std::move(p_message))
    {}
    //  Stop numbers from turning into a result. Without this, `UnitTestResult(1)` becomes into
    //  `UnitTestResult(true)` and passes the test, even when the 1 was meant as an error code.
    //  `UnitTestResult(0)` can also become `UnitTestResult(nullptr)` to crash the code.
    template <typename Number>
        requires (std::is_arithmetic_v<Number> && !std::is_same_v<Number, bool>)
    UnitTestResult(Number) = delete;
};



class UnitTest{
public:
    virtual ~UnitTest() = default;
    UnitTest(std::string name)
        : m_name(std::move(name))
    {}


    template <typename TestType, class... Args>
    static std::unique_ptr<UnitTest> make(Args&&... args){
        return std::make_unique<TestType>(std::forward<Args>(args)...);
    }

    const std::string& name() const{
        return m_name;
    }
    uint64_t memory() const{
        return m_memory;
    }
    size_t threads() const{
        return m_threads;
    }

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const = 0;


protected:
    const std::string m_name;
    uint64_t m_memory = 0;
    size_t m_threads = 1;
};

//  Folder path (end with "/") to hold debugging images and other
//  debugging files for unit tests.
//  This path is inside `DEBUG_PATH()`, which is defined in
//  CommonFramework/GlobalAutoPaths.h.
const std::string& UNIT_TEST_DEBUG_PATH();


//  Forward Declaration
class UnitTestDatabase;







}
#endif
