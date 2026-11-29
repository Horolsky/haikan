/**
 * @file
 * @copyright (c) Copyright 2026 Oleksandr Khorolskyi
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <boost/test/unit_test.hpp>
#include <boost/test/data/test_case.hpp>

#include <boost/variant2.hpp>
#include <sstream>
#include <utility>


#include "haikan/keywords.hpp"
#include "haikan/impl/expression.hpp"
#include "haikan/impl/operator_table.hpp"
#include "haikan/impl/type_registry.hpp"
#include "haikan/impl/interpreter.hpp"
#include "haikan/impl/lua_json_conversion.hpp"
#include "haikan/impl/lua_stream.hpp"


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

BOOST_AUTO_TEST_CASE(NestedNativeQuotationsOutliveTheirEvaluationFrames)
{
    auto const nil = lua::make_object(sol::nil);
    sol::object escaped;
    {
        Expression const nested = Q(Q(Add(1)));
        escaped = Interpreter{nil, nested}.evaluate();
    }

    BOOST_REQUIRE(escaped.is<Encoding>());
    auto const inner = Interpreter{nil, Expression(escaped)}.evaluate();
    BOOST_REQUIRE(inner.is<Encoding>());
    auto const result = Interpreter{lua::make_object(41), Expression(inner)}.evaluate();
    BOOST_REQUIRE(result.is<lua_Integer>());
    BOOST_CHECK_EQUAL(result.as<lua_Integer>(), 42);
}

BOOST_AUTO_TEST_CASE(ScalarQuotationPreservesLuaPayloadIdentity)
{
    auto table = lua::global_state().create_table_with("value", 42);
    auto const result = Interpreter{lua::make_object(sol::nil), Q(Expression(sol::object(table)))}.evaluate();

    BOOST_REQUIRE(result.is<sol::table>());
    BOOST_CHECK(result.as<sol::table>() == table);
}

BOOST_AUTO_TEST_CASE(NativeExpressionEqualityIsStructural)
{
    auto const nil = lua::make_object(sol::nil);
    auto const equal = Interpreter{nil, Q(Add(1)) | Eq(Q(Add(1)))}.evaluate();
    auto const unequal = Interpreter{nil, Q(Add(1)) | Eq(Q(Add(2)))}.evaluate();

    BOOST_REQUIRE(equal.is<bool>());
    BOOST_REQUIRE(unequal.is<bool>());
    BOOST_CHECK(equal.as<bool>());
    BOOST_CHECK(!unequal.as<bool>());
}

BOOST_AUTO_TEST_CASE(FlipRecognizesNativeExpressionOperands)
{
    auto const nil = lua::make_object(sol::nil);
    auto const result = Interpreter{nil, Q(Add(1)) | Flip(Q)}.evaluate();

    BOOST_REQUIRE(result.is<Encoding>());
    BOOST_CHECK(result.as<Encoding>() == Expression(Add(1)).encoding_view().freeze());
}

BOOST_AUTO_TEST_CASE(NativeExpressionsSupportExplicitSerializationRoundTrips)
{
    auto const nil = lua::make_object(sol::nil);
    auto const native = Interpreter{nil, Q(Pipe(Add(1), Mul(2)))}.evaluate();
    BOOST_REQUIRE(native.is<Encoding>());

    auto const serialized = haikan::to_plain_lua(native);
    BOOST_REQUIRE(serialized.is<sol::table>());
    Encoding const restored(serialized);
    BOOST_CHECK(restored == native.as<Encoding>());

    auto const json = lua_to_json(serialized);
    BOOST_REQUIRE(json);
    BOOST_REQUIRE(json->is_object());
    BOOST_CHECK_EQUAL(json->as_object().at("haikan").as_int64(), Encoding::serialization_version);

    std::ostringstream output;
    lua_to_stream(output, native, 0, false);
    BOOST_CHECK_EQUAL(output.str(), "Add(1) | Mul(2)");
}

BOOST_AUTO_TEST_CASE(NativeExpressionAstIsOpaqueToLua)
{
    auto state = lua::global_state();
    auto const native = Interpreter{lua::make_object(sol::nil), Q(Add(1))}.evaluate();
    state["native_expression"] = native;

    auto* const raw_state = state.lua_state();
    BOOST_REQUIRE_EQUAL(luaL_loadstring(raw_state, "return native_expression.keywords"), LUA_OK);
    BOOST_CHECK(lua_pcall(raw_state, 0, 1, 0) != LUA_OK);
    lua_pop(raw_state, 1);
}

BOOST_AUTO_TEST_CASE(DefaultOperatorAcceptsEitherOperandAlone)
{
    auto state = lua::global_state();
    for (int const index : {2, 1})
    {
        BOOST_TEST_CONTEXT("operand at index " << index)
        {
            auto const args = state.create_table_with(index, 42);
            auto const result = Interpreter{sol::object(args), D}.evaluate();
            BOOST_REQUIRE(result.is<int>());
            BOOST_CHECK_EQUAL(result.as<int>(), 42);
        }
    }
}

BOOST_AUTO_TEST_CASE(DefaultOperatorReturnsNilForAnEmptyPair)
{
    auto const args = lua::global_state().create_table();
    auto const result = Interpreter{sol::object(args), D}.evaluate();
    BOOST_CHECK(result == sol::nil);
}

BOOST_AUTO_TEST_CASE(DefaultOperatorPreservesFalse)
{
    auto const args = lua::global_state().create_table_with(1, false, 2, 42);
    auto const result = Interpreter{sol::object(args), D}.evaluate();
    BOOST_REQUIRE(result.get_type() == sol::type::boolean);
    BOOST_CHECK(!result.as<bool>());
}

BOOST_AUTO_TEST_CASE(MalformedSerializedExpressionsReportHaikanErrors)
{
    auto state = lua::global_state();
    auto const make_encoding = [&] {
        return state.create_table_with(
            "haikan", impl::Encoding::serialization_version,
            "keywords", state.create_table_with(1, "Pipe", 2, "Id"),
            "depths", state.create_table_with(1, 0, 2, 1),
            "data", state.create_table());
    };
    auto const check = [&](sol::table const& encoded) {
        auto const expect_error = [](sol::object const& result) {
            BOOST_REQUIRE(result.is<error>());
            BOOST_CHECK_EQUAL(result.as<error>().what, "malformed serialized expression");
        };
        auto const nil = lua::make_object(sol::nil);
        expect_error(Interpreter{nil, Expression(sol::object(encoded))}.evaluate());
        auto const args = state.create_table_with(1, state.create_table(), 2, encoded);
        expect_error(Interpreter{sol::object(args), Map}.evaluate());
        expect_error(Interpreter{sol::object(encoded), ~Map(Expression(sol::object(state.create_table())))}
                         .evaluate());
    };

    auto wrong_type = make_encoding();
    wrong_type["data"] = 42;
    check(wrong_type);
    auto wrong_version = make_encoding();
    wrong_version["haikan"] = impl::Encoding::serialization_version + 1;
    check(wrong_version);
    auto missing = make_encoding();
    missing["keywords"] = sol::nil;
    check(missing);
    auto short_depths = make_encoding();
    short_depths["depths"][2] = sol::nil;
    check(short_depths);
    auto extra_data = make_encoding();
    extra_data["data"][4] = 42;
    check(extra_data);
    auto unknown = make_encoding();
    unknown["keywords"][2] = "IdSuffix";
    check(unknown);
    for (lua_Number const invalid_depth : {-1.0, 1.5, 2.0})
    {
        auto invalid = make_encoding();
        invalid["depths"][2] = invalid_depth;
        check(invalid);
    }
    auto invalid_root = make_encoding();
    invalid_root["depths"][1] = 1;
    check(invalid_root);
    auto invalid_types = make_encoding();
    invalid_types["types"] = state.create_table_with(2, "invalid");
    check(invalid_types);
}

BOOST_AUTO_TEST_CASE(CanonicalMapRejectsEmptyOperandWithCyclicInput)
{
    auto state = lua::global_state();
    auto const empty = state.create_table_with(
        "haikan", Encoding::serialization_version,
        "keywords", state.create_table(),
        "depths", state.create_table(),
        "data", state.create_table());
    auto args = state.create_table();
    args[1] = args;
    args[2] = empty;

    auto const result = Interpreter{sol::object(args), Map}.evaluate();
    BOOST_REQUIRE(result.is<error>());
    BOOST_CHECK_EQUAL(result.as<error>().what, "invalid operands");
    BOOST_CHECK_EQUAL(result.as<error>().where, "Map");
}

BOOST_AUTO_TEST_CASE(FlipRejectsEmptyOperandBeforeReconstruction)
{
    auto const empty = Encoding{}.to_object();
    auto const input = lua::global_state().create_table();
    auto const result = Interpreter{empty, ~Map(Expression(sol::object(input)))}.evaluate();

    BOOST_REQUIRE(result.is<error>());
    BOOST_CHECK_EQUAL(result.as<error>().what, "invalid operands");
    BOOST_CHECK_EQUAL(result.as<error>().where, "Flip");
}

BOOST_AUTO_TEST_CASE(ConditionalsPropagateMalformedPayloadErrors)
{
    auto state = lua::global_state();
    for (auto const* opcode : {"_Select", "_Forward"})
    {
        auto const encoded = state.create_table_with(
            "haikan", Encoding::serialization_version,
            "keywords", state.create_table_with(1, opcode),
            "depths", state.create_table_with(1, 1),
            "data", state.create_table());
        for (Expression const& clause : {If(True, 42), Elif(True, 42), Else(42)})
        {
            BOOST_TEST_CONTEXT(opcode << " passed to " << clause.prettify())
            {
                auto const result = Interpreter{sol::object(encoded), clause}.evaluate();
                BOOST_REQUIRE(result.is<error>());
                BOOST_CHECK_EQUAL(result.as<error>().what, "malformed serialized expression");
                BOOST_CHECK_EQUAL(result.as<error>().where, "Encoding");
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(ConditionalPayloadRequiresExactlyOneChild)
{
    auto state = lua::global_state();
    for (auto const* opcode : {"_Select", "_Forward"})
    {
        auto keywords = state.create_table_with(1, opcode);
        auto depths = state.create_table_with(1, 0);
        auto const encoded = state.create_table_with(
            "haikan", Encoding::serialization_version,
            "keywords", keywords,
            "depths", depths,
            "data", state.create_table());

        auto const check = [&] {
            auto const result = Interpreter{sol::object(encoded), Else(42)}.evaluate();
            BOOST_REQUIRE(result.is<error>());
            BOOST_CHECK_EQUAL(result.as<error>().what, "invalid conditional payload arity");
            BOOST_CHECK_EQUAL(result.as<error>().where, opcode);
        };
        check();

        keywords[2] = "Id";
        depths[2] = 1;
        keywords[3] = "Id";
        depths[3] = 1;
        check();
    }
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
