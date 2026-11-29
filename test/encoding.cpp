/**
 * @file
 * @copyright (c) Copyright 2026 Oleksandr Khorolskyi
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <boost/test/unit_test.hpp>
#include <boost/describe.hpp>

#include "haikan/error.hpp"
#include "haikan/impl/encoding.hpp"
#include "haikan/impl/type_registry.hpp"


struct EncodingPayload
{
    int value;

    friend bool operator==(EncodingPayload const& lhs, EncodingPayload const& rhs)
    {
        return lhs.value == rhs.value;
    }
};

BOOST_DESCRIBE_STRUCT(EncodingPayload, (), (value))

using haikan::impl::Encoding;
using haikan::impl::Keyword;
using haikan::impl::is_link_token;
using haikan::impl::is_preproc_token;

namespace
{

struct EncodingLuaSuite
{
    sol::state state;

    sol::object object(int value)
    {
        return sol::make_object(state, value);
    }
};

} // namespace

BOOST_FIXTURE_TEST_SUITE(EncodingLuaTests, EncodingLuaSuite)

BOOST_AUTO_TEST_CASE(ClassifiesStringTokens)
{
    BOOST_CHECK(is_preproc_token(sol::make_object(state, "$[value]")));
    BOOST_CHECK(!is_preproc_token(sol::make_object(state, "$value")));
    BOOST_CHECK(is_link_token(sol::make_object(state, "$value")));
    BOOST_CHECK(!is_link_token(sol::make_object(state, "$[value]")));
    BOOST_CHECK(!is_link_token(object(1)));
}

BOOST_AUTO_TEST_CASE(ConstructsLiteralAndTokens)
{
    Encoding literal(object(7));
    Encoding preproc(sol::make_object(state, "$[value]"));
    Encoding link(sol::make_object(state, "$value"));

    BOOST_CHECK_EQUAL(literal.size(), 1U);
    BOOST_CHECK(literal.keywords_.front() == Keyword::_Literal);
    BOOST_CHECK(preproc.keywords_.front() == Keyword::PreProc);
    BOOST_CHECK(link.keywords_.front() == Keyword::Link);
}

BOOST_AUTO_TEST_CASE(UnmarkedSerializedFieldsRemainLiteralData)
{
    auto keywords = state.create_table_with(
        "keywords", state.create_table_with(1, "testing", 2, "automation"));
    auto arrays = state.create_table_with(
        "depths", state.create_table_with(1, 1, 2, 2, 3, 3),
        "data", state.create_table_with(1, 10, 2, 20, 3, 30));
    auto unmarked_encoding = state.create_table_with(
        "keywords", state.create_table_with(1, "Pipe"),
        "depths", state.create_table_with(1, 0),
        "data", state.create_table());

    Encoding keyword_literal{sol::object(keywords)};
    Encoding array_literal{sol::object(arrays)};
    Encoding unmarked_literal{sol::object(unmarked_encoding)};

    BOOST_CHECK(keyword_literal.keywords_.front() == Keyword::_Literal);
    BOOST_CHECK(array_literal.keywords_.front() == Keyword::_Literal);
    BOOST_CHECK(unmarked_literal.keywords_.front() == Keyword::_Literal);
    BOOST_CHECK(keyword_literal.data_.front().as<sol::table>() == keywords);
    BOOST_CHECK(array_literal.data_.front().as<sol::table>() == arrays);
    BOOST_CHECK(unmarked_literal.data_.front().as<sol::table>() == unmarked_encoding);
}

BOOST_AUTO_TEST_CASE(MarkedPartialEncodingIsRejected)
{
    auto partial = state.create_table_with(
        "haikan", Encoding::serialization_version,
        "keywords", state.create_table_with(1, "Pipe"));
    sol::object failure;

    Encoding decoded(sol::object(partial), &failure);

    BOOST_CHECK(failure.valid());
    BOOST_CHECK(decoded.keywords_.front() == Keyword::_Literal);
    BOOST_CHECK(decoded.data_.front().is<haikan::error>());
}

BOOST_AUTO_TEST_CASE(SlicesAndTraversesTrees)
{
    Encoding tree{};
    tree.push_back(Keyword::Add, 0, object(0));
    tree.push_back(Keyword::Mul, 1, object(1));
    tree.push_back(Keyword::_Literal, 2, object(2));
    tree.push_back(Keyword::_Literal, 1, object(3));

    Encoding first = haikan::impl::EncodingView(tree).child(0).freeze();
    Encoding last = haikan::impl::EncodingView(tree).child(-1).freeze();

    BOOST_CHECK_EQUAL(haikan::impl::EncodingView(tree).arity(), 2U);
    BOOST_CHECK_EQUAL(first.size(), 2U);
    BOOST_CHECK(first.keywords_.front() == Keyword::Mul);
    BOOST_CHECK_EQUAL(last.size(), 1U);
    BOOST_CHECK_EQUAL(last.data_.front().as<int>(), 3);
    BOOST_CHECK_EQUAL(haikan::impl::EncodingView(tree).children().size(), 2U);
    BOOST_CHECK(haikan::impl::EncodingView(tree).slice(4, 1).size() == 0U);
}

BOOST_AUTO_TEST_CASE(AppendsAtRootDepth)
{
    Encoding root(object(0));
    Encoding tail{};
    tail.push_back(Keyword::Mul, 0, object(1));
    tail.push_back(Keyword::_Literal, 1, object(2));

    root.append_to_root(std::move(tail));

    BOOST_CHECK_EQUAL(root.size(), 3U);
    BOOST_CHECK_EQUAL(root.depths_[1], 1U);
    BOOST_CHECK_EQUAL(root.depths_[2], 2U);
}

BOOST_AUTO_TEST_CASE(AppendsBorrowedViewAtRootDepth)
{
    Encoding root(object(0));
    Encoding tail{};
    tail.push_back(Keyword::Mul, 0, object(1));
    tail.push_back(Keyword::_Literal, 1, object(2));

    root.append_to_root(haikan::impl::EncodingView(tail));

    BOOST_CHECK_EQUAL(root.size(), 3U);
    BOOST_CHECK_EQUAL(root.depths_[1], 1U);
    BOOST_CHECK_EQUAL(root.depths_[2], 2U);
    BOOST_CHECK_EQUAL(root.data_[2].as<int>(), 2);
}

BOOST_AUTO_TEST_CASE(ToValueUsesNativeExpressionsAndPreservesScalarPayloads)
{
    sol::object payload = sol::make_object(state, EncodingPayload{42});
    Encoding literal(payload);
    Encoding expression(Keyword::Add, {Encoding(object(1))});
    Encoding empty_encoding;

    sol::object const scalar = haikan::impl::EncodingView(literal).to_value();
    sol::object const native = haikan::impl::EncodingView(expression).to_value();
    sol::object const empty = haikan::impl::EncodingView(empty_encoding).to_value();

    BOOST_CHECK(scalar == payload);
    BOOST_REQUIRE(native.is<Encoding>());
    BOOST_CHECK(native.as<Encoding>() == expression);
    BOOST_CHECK(empty == sol::nil);
}

BOOST_AUTO_TEST_CASE(NativeEncodingConstructionCopiesStructureAndLuaReferences)
{
    auto table = state.create_table_with("value", 42);
    Encoding original(Keyword::Q, {Encoding(sol::object(table))});
    sol::object native = haikan::impl::EncodingView(original).to_value();

    Encoding copy(native);

    BOOST_CHECK(copy == original);
    BOOST_CHECK(copy.data_[1] == original.data_[1]);
    table["value"] = 17;
    BOOST_CHECK_EQUAL(copy.data_[1].as<sol::table>().get<int>("value"), 17);
}

BOOST_AUTO_TEST_CASE(EmptyAndMissingChildrenAreSafe)
{
    Encoding empty{};

    BOOST_CHECK_EQUAL(haikan::impl::EncodingView(empty).child_idx(0), 0U);
    BOOST_CHECK(haikan::impl::EncodingView(empty).child(0).size() == 0U);
    BOOST_CHECK(haikan::impl::EncodingView(empty).subtree(0).size() == 0U);
}

BOOST_AUTO_TEST_CASE(EmptyEncodingRoundTrips)
{
    Encoding const original{};
    Encoding const restored(original.to_object());

    BOOST_CHECK(restored == original);
}

BOOST_AUTO_TEST_CASE(EmptyEncodingRejectsDataEntries)
{
    Encoding const original{};
    sol::table serialized = original.to_object();
    sol::table data = serialized["data"];
    data[1] = 42;

    sol::object failure;
    Encoding const restored(serialized, &failure);

    BOOST_CHECK(failure.is<haikan::error>());
}

BOOST_AUTO_TEST_CASE(ToObjectPreservesPlainPayload)
{
    Encoding encoding{};
    encoding.push_back(Keyword::Add, 0, object(17));

    sol::table result = encoding.to_object();
    sol::table data = result["data"];

    BOOST_CHECK_EQUAL(result.get<lua_Integer>("haikan"), Encoding::serialization_version);
    BOOST_CHECK_EQUAL(data.get<int>(1), 17);
}

BOOST_AUTO_TEST_CASE(ToObjectSolifiesRegisteredUserdata)
{
    EncodingPayload expected{42};
    sol::object payload = sol::make_object(state, expected);
    state["payload"] = payload;

    BOOST_CHECK_THROW(state.script("return payload.value == 42").get<bool>(), sol::error);
    haikan::impl::TypeRegistry registry;
    registry.Add(haikan::type<EncodingPayload>);
    registry.init(state);
    BOOST_REQUIRE(state.script("return payload.value == 42").get<bool>());

    Encoding encoding{};
    encoding.push_back(Keyword::Add, 0, payload);

    sol::table result = encoding.to_object();
    sol::table data = result["data"];
    sol::object serialized = data[1];

    BOOST_REQUIRE(serialized.is<sol::table>());
    BOOST_CHECK_EQUAL(serialized.as<sol::table>().get<int>("value"), expected.value);

}

BOOST_AUTO_TEST_SUITE_END()
