/**
 * @file
 * @copyright (c) Copyright 2026 Oleksandr Khorolskyi
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <boost/test/unit_test.hpp>
#include <boost/test/data/test_case.hpp>

#include <boost/variant2.hpp>
#include <utility>


#include "haikan/keywords.hpp"
#include "haikan/impl/expression.hpp"
#include "haikan/impl/operator_table.hpp"
#include "haikan/impl/type_registry.hpp"
#include "haikan/impl/interpreter.hpp"


#include "fixture/samples.hpp"
#include "fixture/assertions.hpp"

namespace utf = boost::unit_test;
using namespace haikan;
using namespace haikan::impl;

BOOST_AUTO_TEST_CASE(FrameMetadataIsInvariant)
{
    Expression const expression = Map(Add(1));
    Interpreter::Frame borrowed{expression.encoding_view()};
    BOOST_CHECK(borrowed.opcode() == Keyword::Map);
    BOOST_CHECK_EQUAL(borrowed.attributes(), keyword_attributes(Keyword::Map));

    Interpreter::Frame owned{Encoding(Keyword::Pipe)};
    Interpreter::Frame moved{std::move(owned)};
    BOOST_CHECK(moved.opcode() == Keyword::Pipe);
    BOOST_CHECK(moved.expr.opcode() == moved.opcode());
    BOOST_CHECK_EQUAL(moved.attributes(), keyword_attributes(Keyword::Pipe));
    BOOST_CHECK((moved.attributes() & attr::accepts_error) != 0);
    BOOST_CHECK((moved.attributes() & attr::accepts_stream) != 0);

    Interpreter::Frame synthetic;
    BOOST_CHECK(synthetic.opcode() == Keyword::Undefined);
    BOOST_CHECK_EQUAL(synthetic.attributes(), 0U);
}

BOOST_AUTO_TEST_CASE(UnimplementedHigherOrderKeywordReturnsError)
{
    auto const nil = lua::make_object(sol::nil);
    auto const result = Interpreter{nil, Sort}.evaluate();
    BOOST_REQUIRE(result.is<error>());
    BOOST_CHECK_EQUAL(result.as<error>().what, "not implemented");
    BOOST_CHECK_EQUAL(result.as<error>().where, "Sort");
}

BOOST_AUTO_TEST_CASE(CanonicalHigherOrderDecodesQuotesAfterTheirFramesReturn)
{
    auto const values = lua::global_state().create_table_with(1, 10, 2, 20);
    Expression const input{sol::object(values)};
    Expression const canonical = (input & Id) | Map;
    auto const nil = lua::make_object(sol::nil);
    auto const expected = Interpreter{nil, input | Map(Id)}.evaluate();

    for (Expression const& quote : {
        Q(Id) | ~Q,
        1 | Arange | Map(Q(Id)) | First,
    })
    {
        auto const actual = Interpreter{nil, quote | canonical}.evaluate();
        BOOST_CHECK_EQUAL(Expression(actual).prettify(), Expression(expected).prettify());
    }
}

BOOST_AUTO_TEST_CASE(CanonicalHigherOrderDecodesValueEqualToUnrelatedQuote)
{
    auto const values = lua::global_state().create_table_with(1, false);
    Expression const input{sol::object(values)};
    Expression const expression = Q(2.0) | (input & Expression(2)) | Map;
    auto const result = Interpreter{lua::make_object(sol::nil), expression}.evaluate();
    BOOST_REQUIRE(result.get_type() == sol::type::table);
    sol::object const element = result.as<sol::table>()[1];
    auto* const state = element.lua_state();
    element.push();
    bool const is_integer = lua_isinteger(state, -1);
    lua_pop(state, 1);
    BOOST_CHECK(is_integer);
    BOOST_CHECK_EQUAL(element.as<int>(), 2);
}

BOOST_AUTO_TEST_CASE(CanonicalAndExplicitHigherOrderDecodeTheSameExpression)
{
    auto const values = lua::global_state().create_table_with(1, false, 2, true);
    Expression const input{sol::object(values)};
    auto const nil = lua::make_object(sol::nil);
    auto const explicit_result = Interpreter{nil, input | Map(Bool | Not)}.evaluate();
    auto const canonical_result = Interpreter{nil, (input & Q(Bool | Not)) | Map}.evaluate();
    BOOST_CHECK_EQUAL(Expression(canonical_result).prettify(), "{true,false}");
    BOOST_CHECK_EQUAL(Expression(canonical_result).prettify(), Expression(explicit_result).prettify());
}

// Boost.Test stores each case argument until teardown. Store indices so the
// Lua-backed samples are destroyed before their Lua state.
BOOST_DATA_TEST_CASE(Evaluate, utf::data::xrange(TestSamples().size()), index)
{
    auto const& sample = TestSamples()[index];
    impl::TypeRegistry tr{};
        tr.Add(type<lua_Number>);
        tr.Add(type<lua_Integer>);
        tr.Add(type<bool>);
        tr.Add(type<Vr>);
        tr.Add(type<Vi>);
        tr.Add(type<Vb>);

    OperatorRegistry()
        .AddSignature(type<lua_Number>, template_list<std::vector>)
        .Connects(type<lua_Integer>, template_list<std::vector>)
        .AddSignature(type<bool>, template_list<std::list>);

    tr.init(lua::global_state());


    Logger::set_max_level(Logger::DEBUG);


    std::stringstream ss;
    sol::object result;
    EvalContext ctx = EvalContext::make();
    Interpreter vm {{}, sample.expr, ctx};

    try
    {

        BOOST_TEST_INFO("Expression: " << sample.expr.prettify());
        BOOST_TEST_INFO("Expected: " << sample.expected.prettify());

        result = vm.evaluate();

        assert_not_an_error(result);

        BOOST_TEST_INFO("Result: " << Expression(result).prettify());
        BOOST_TEST_INFO("Log: \n" << ctx.log);
        BOOST_CHECK_EQUAL(Expression(result).prettify(), sample.expected.prettify());
    }
    catch(const std::exception& e)
    {
        BOOST_FAIL("Exception thrown: " << e.what());
    }
}
