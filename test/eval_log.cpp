/**
 * @file
 * @copyright (c) Copyright 2026 Oleksandr Khorolskyi
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <boost/test/unit_test.hpp>
#include <boost/test/data/test_case.hpp>

#include <boost/variant2.hpp>


#include "haikan/keywords.hpp"
#include "haikan/impl/expression.hpp"
#include "haikan/impl/operator_table.hpp"
#include "haikan/impl/type_registry.hpp"
#include "haikan/impl/interpreter.hpp"

#include "fixture/assertions.hpp"



namespace utf = boost::unit_test;
using namespace haikan;
using namespace haikan::impl;


using Vr = std::vector<double>;
using Vi = std::vector<std::int64_t>;
using Vb = std::list<bool>;

struct EvalLogSample
{
    Expression (*expr)();
    std::string expected;
    EvaluationPolicy policy{EvaluationPolicy::Eager};

    friend std::ostream& operator<<(std::ostream& os, EvalLogSample const& sample)
    {
        return os << sample.expr().prettify();
    }
};

std::vector<EvalLogSample> EvalLogSamples()
{
    return {

            {[] { return Vi{1,2,3} | Map(Add(1)) | Each(Lt(3)); }, R"(
      ┌── 1 | Add(1) = 2
      ├── 2 | Add(1) = 3
      ├── 3 | Add(1) = 4
   ┌── {1,2,3} | Map(Add(1)) = {2,3,4}
   │   ┌── 2 | Lt(3) = true
   │   ├── 3 | Lt(3) = false
   ├── {2,3,4} | Each(Lt(3)) = false
□  {1,2,3} | Map(Add(1)) | Each(Lt(3)) = false
)", EvaluationPolicy::Eager},

      {[] { return Vi{1,2,3} | Map(Add(1)) | Each(Lt(3)); }, R"(
      ┌── 1 | Add(1) = 2
      ├── 2 | Add(1) = 3
   ┌── {1,2,3} | Map(Add(1)) = {2,3,...}
   │   ┌── 2 | Lt(3) = true
   │   ├── 3 | Lt(3) = false
   ├── {2,3,...} | Each(Lt(3)) = false
□  {1,2,3} | Map(Add(1)) | Each(Lt(3)) = false
)", EvaluationPolicy::Lazy},

      {[] { return 5 | Arange | Fold(Add); }, R"(
   ┌── 5 | Arange = {0,1,2,3,4}
   │   ┌── {0,1} | Add = 1
   │   ├── {1,2} | Add = 3
   │   ├── {3,3} | Add = 6
   │   ├── {6,4} | Add = 10
   ├── {0,1,2,3,4} | Fold(Add) = 10
□  5 | Arange | Fold(Add) = 10
)", EvaluationPolicy::Lazy},
        {[] { return 5 | Mul(0.0); }, R"(
   ┌── 5 | Mul(0.0) = 0.0
□  5 | Mul(0.0) = 0.0
)"},
        {[] { return 3 | Add(2); }, R"(
   ┌── 3 | Add(2) = 5
□  3 | Add(2) = 5
)"},
        {[] { return Vr{1,2,3,4.25E1} | Fold(Add) & Size | Div; }, R"(
         ┌── {1.0,2.0} | Add = 3.0
         ├── {3.0,3.0} | Add = 6.0
         ├── {6.0,42.5} | Add = 48.5
      ┌── {1.0,2.0,3.0,42.5} | Fold(Add) = 48.5
      ├── {1.0,2.0,3.0,42.5} | Size = 4
   ┌── {1.0,2.0,3.0,42.5} | Fold(Add) & Size = {48.5,4}
   ├── {48.5,4} | Div = 12.125
□  {1.0,2.0,3.0,42.5} | (Fold(Add) & Size) | Div = 12.125
)"},
        {[] { return Vi{2, 3} | Add | Mul(Pi | Add(Pi | Neg)) | Add(Q(42)); }, R"(
   ┌── {2,3} | Add = 5
   │            ┌── 3.1415926535898 | Neg = -3.1415926535898
   │         ┌── Pi | Neg = -3.1415926535898
   │      ┌── 3.1415926535898 | Add(Pi | Neg) = 0.0
   │   ┌── Pi | Add(Pi | Neg) = 0.0
   ├── 5 | Mul(Pi | Add(Pi | Neg)) = 0.0
   ├── 0.0 | Add(Q(42)) = 42.0
□  {2,3} | Add | Mul(Pi | Add(Pi | Neg)) | Add(Q(42)) = 42.0
)"},
        {[] { return 42 | If(Lt(11), "lol") | Elif(Eq(42), "kek") | Else("fail"); }, R"(
      ┌── 42 | Lt(11) = false
   ┌── 42 | If(Lt(11), "lol") = _Forward(42)
   │   ┌── 42 | Eq(42) = true
   ├── _Forward(42) | Elif(Eq(42), "kek") = _Select("kek")
   ├── _Select("kek") | Else("fail") = "kek"
□  42 | If(Lt(11), "lol") | Elif(Eq(42), "kek") | Else("fail") = "kek"
)"},
        {[] { return Vb{true,false,true,true} | Fold(And); }, R"(
      ┌── {true,false} | And = false
   ┌── {true,false,true,true} | Fold(And) = false
□  {true,false,true,true} | Fold(And) = false
)"},

    {[] { return Q(Add) | ~Fold({1,2,3}); }, R"(
         ┌── {1,2} | Add = 3
         ├── {3,3} | Add = 6
      ┌── {1,2,3} | Fold(Add) = 6
   ┌── Add | ~Fold({1,2,3}) = 6
□  Q(Add) | ~Fold({1,2,3}) = 6
)"},

    {[] { return Q(Add(2), Mul(2)) | ~Juxt(3); },R"(
         ┌── 3 | Add(2) = 5
         ├── 3 | Mul(2) = 6
      ┌── 3 | Add(2) & Mul(2) = {5,6}
   ┌── (Add(2), Mul(2)) | ~Juxt(3) = {5,6}
□  Q(Add(2), Mul(2)) | ~Juxt(3) = {5,6}
)"},

      {[] { return Vi{1,2,3} | Map(Add(1)) | Each(Lt(3)); }, R"(
      ┌── 1 | Add(1) = 2
      ├── 2 | Add(1) = 3
      ├── 3 | Add(1) = 4
   ┌── {1,2,3} | Map(Add(1)) = {2,3,4}
   │   ┌── 2 | Lt(3) = true
   │   ├── 3 | Lt(3) = false
   ├── {2,3,4} | Each(Lt(3)) = false
□  {1,2,3} | Map(Add(1)) | Each(Lt(3)) = false
)"},
    };





}


BOOST_DATA_TEST_CASE(EvalLog, utf::data::make(EvalLogSamples()), sample)
{
    OperatorRegistry()
        .AddSignature(type<lua_Number>, template_list<std::vector, std::set>)
        .Connects(type<lua_Integer>, template_list<std::vector, std::set>)

        .AddSignature(type<lua_Integer>, template_list<std::vector, std::set>)
        .Connects(type<lua_Number>, template_list<std::vector, std::set>)


        // .Connects(type<int>, template_list<std::vector, std::set>)
        // .AddSignature(type<lua_Number>, template_list<std::vector, std::set>)
        // .AddSignature(type<double>, template_list<std::vector, std::set>)
        // .Connects(type<int>, template_list<std::vector, std::set>)
        ;
    impl::TypeRegistry tr{};
    tr.Add(type<lua_Number>);
    tr.Add(type<lua_Integer>);
    tr.Add(type<Vr>);
    tr.Add(type<Vi>);
    tr.Add(type<Vb>);
    tr.init(lua::global_state());

    auto expr = sample.expr();
    EvalContext ctx = EvalContext::make();
    Interpreter vm {{}, expr, ctx, sample.policy};
    sol::object result = vm.evaluate();

    assert_not_an_error(result);

    std::stringstream observed;
    observed << '\n' << ctx.log;
    BOOST_CHECK_EQUAL(observed.str(), sample.expected);
}
