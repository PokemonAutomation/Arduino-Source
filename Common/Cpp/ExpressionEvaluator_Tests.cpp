/*  Expression Evaluator Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <map>
#include <string>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/ExpressionEvaluator.h"
#include "ExpressionEvaluator_Tests.h"
#include "TestRunners/UnitTestDatabase.h"

namespace PokemonAutomation{
namespace{



bool evaluate(
    const std::map<std::string, int64_t>& variables,
    const std::string& expression,
    int64_t expected,
    std::string& error
){
    try{
        int64_t actual = parse_expression(variables, expression);
        if (actual != expected){
            error = "parse_expression(\"" + expression + "\"): expected "
                + std::to_string(expected) + ", got " + std::to_string(actual);
            return false;
        }
    }catch (const ParseException& parse_error){
        error = "parse_expression(\"" + expression + "\"): " + parse_error.message();
        return false;
    }
    return true;
}



bool rejects(const std::string& expression, std::string& error){
    try{
        int64_t actual = parse_expression({}, expression);
        error = "parse_expression(\"" + expression + "\"): expected ParseException, got "
            + std::to_string(actual);
        return false;
    }catch (const ParseException&){
        return true;
    }
}



class Test_ExpressionEvaluator_Constants : public UnitTest{
public:
    Test_ExpressionEvaluator_Constants()
        : UnitTest("Common::ExpressionEvaluator - Constants")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        std::string error;
        if (!evaluate({}, "0", 0, error)){
            return error;
        }
        if (!evaluate({}, "42", 42, error)){
            return error;
        }
        return true;
    }
};



class Test_ExpressionEvaluator_Operators : public UnitTest{
public:
    Test_ExpressionEvaluator_Operators()
        : UnitTest("Common::ExpressionEvaluator - Operators")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        //  These must all be read to the end; any of them reaching the end
        //  of the token list wrong gives a wrong result.
        std::string error;
        if (!evaluate({}, "2+3*4", 14, error)){
            return error;
        }
        if (!evaluate({}, "1+2*3", 7, error)){
            return error;
        }
        if (!evaluate({}, "2*3*4", 24, error)){
            return error;
        }
        if (!evaluate({}, "2+3+4", 9, error)){
            return error;
        }
        if (!evaluate({}, "10-4-3", 3, error)){
            return error;
        }
        if (!evaluate({}, "100-50-25", 25, error)){
            return error;
        }
        return true;
    }
};



class Test_ExpressionEvaluator_ImpliedMultiplication : public UnitTest{
public:
    Test_ExpressionEvaluator_ImpliedMultiplication()
        : UnitTest("Common::ExpressionEvaluator - Implied Multiplication")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        std::string error;
        if (!evaluate({}, "2 3", 6, error)){
            return error;
        }
        if (!evaluate({}, "2 3+1", 7, error)){
            return error;
        }
        return true;
    }
};



class Test_ExpressionEvaluator_Variables : public UnitTest{
public:
    Test_ExpressionEvaluator_Variables()
        : UnitTest("Common::ExpressionEvaluator - Variables")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const std::map<std::string, int64_t> variables = {
            {"s", 1},
            {"m", 60},
            {"h", 3600},
            {"x", 5},
        };
        std::string error;
        if (!evaluate(variables, "30s", 30, error)){
            return error;
        }
        if (!evaluate(variables, "2m+30s", 150, error)){
            return error;
        }
        if (!evaluate(variables, "1h+1m", 3660, error)){
            return error;
        }
        if (!evaluate(variables, "2x+1", 11, error)){
            return error;
        }
        return true;
    }
};



class Test_ExpressionEvaluator_UnaryMinus : public UnitTest{
public:
    Test_ExpressionEvaluator_UnaryMinus()
        : UnitTest("Common::ExpressionEvaluator - Unary Minus")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        std::string error;
        if (!evaluate({}, "-5", -5, error)){
            return error;
        }
        if (!evaluate({}, "-5+3", -2, error)){
            return error;
        }
        if (!evaluate({}, "3-5", -2, error)){
            return error;
        }
        return true;
    }
};



class Test_ExpressionEvaluator_Overflow : public UnitTest{
public:
    Test_ExpressionEvaluator_Overflow()
        : UnitTest("Common::ExpressionEvaluator - Overflow")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        std::string error;
        if (!rejects("9223372036854775807+1", error)){
            return error;
        }
        if (!rejects("99999999999999999999", error)){
            return error;
        }
        return true;
    }
};



class Test_ExpressionEvaluator_Errors : public UnitTest{
public:
    Test_ExpressionEvaluator_Errors()
        : UnitTest("Common::ExpressionEvaluator - Errors")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        std::string error;
        if (!rejects("2+", error)){
            return error;
        }
        if (!rejects("+", error)){
            return error;
        }
        if (!rejects("abc", error)){
            return error;
        }
        if (!rejects("", error)){
            return error;
        }
        return true;
    }
};



} //  anonymous namespace



void add_tests_ExpressionEvaluator(UnitTestDatabase& database){
    database.add<Test_ExpressionEvaluator_Constants>();
    database.add<Test_ExpressionEvaluator_Operators>();
    database.add<Test_ExpressionEvaluator_ImpliedMultiplication>();
    database.add<Test_ExpressionEvaluator_Variables>();
    database.add<Test_ExpressionEvaluator_UnaryMinus>();
    database.add<Test_ExpressionEvaluator_Overflow>();
    database.add<Test_ExpressionEvaluator_Errors>();
}



}
