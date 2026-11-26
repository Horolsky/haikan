/**
 * @file
 * @copyright (c) Copyright 2026 Oleksandr Khorolskyi
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <limits>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

#include "haikan/impl/expression.hpp"
#include "haikan/impl/interpreter.hpp"
#include "haikan/impl/lua_state.hpp"
#include "haikan/impl/operator_table.hpp"
#include "haikan/impl/stream.hpp"
#include "haikan/impl/type_registry.hpp"
#include "haikan/keywords.hpp"
#include "haikan/null.hpp"

using namespace haikan;
using namespace haikan::impl;

namespace {

struct Probe
{
    std::size_t pulls{0};
    std::size_t cancellations{0};
    std::size_t finishes{0};
};

struct NonSequenceUserdata
{
    int value{0};
};

class ProbeSource final : public StreamSource
{
public:
    ProbeSource(std::vector<sol::object> values, std::shared_ptr<Probe> probe)
        : values_{std::move(values)}, probe_{std::move(probe)}
    {
    }

    boost::optional<sol::object> pull() override
    {
        ++probe_->pulls;
        if (cancelled_ || index_ == values_.size())
        {
            return boost::none;
        }
        return {values_[index_++]};
    }

    void cancel() noexcept override
    {
        if (!cancelled_)
        {
            cancelled_ = true;
            ++probe_->cancellations;
        }
    }

    void finish() noexcept override { ++probe_->finishes; }

private:
    std::vector<sol::object> values_;
    std::shared_ptr<Probe> probe_;
    std::size_t index_{0};
    bool cancelled_{false};
};

sol::object evaluate(sol::object input, Expression const& expression,
                     EvaluationPolicy policy = EvaluationPolicy::Eager)
{
    Interpreter interpreter{std::move(input), expression, policy};
    return interpreter.evaluate();
}

struct StreamFixture
{
    StreamFixture()
    {
        TypeRegistry registry;
        registry.Add(type<lua_Number>);
        registry.Add(type<lua_Integer>);
        registry.Add(type<std::vector<lua_Integer>>);
        registry.Add(type<NonSequenceUserdata>);
        registry.init(lua::global_state());
    }
};

} // namespace

BOOST_FIXTURE_TEST_SUITE(StreamEvaluation, StreamFixture)

BOOST_AUTO_TEST_CASE(ArangeMapFilterMaterializesExplicitly)
{
    Expression const expression = 5 | Arange | Map(Add(1))
        | Filter(Gt(2)) | ToList;
    sol::object const result = evaluate(lua::make_object(sol::nil), expression);
    BOOST_CHECK_EQUAL(Expression(result).prettify(), "{3,4,5}");
}

BOOST_AUTO_TEST_CASE(CollectionAdapterAndNestedExpression)
{
    sol::table input = lua::create_table(3, 0);
    input[1] = 1;
    input[2] = 2;
    input[3] = 3;
    auto stream = Stream::make(input);
    Expression const expression = Map(Add(1) | Mul(2)) | ToList;
    sol::object const result = evaluate(
        lua::make_object(stream), expression, EvaluationPolicy::Lazy);
    BOOST_CHECK_EQUAL(Expression(result).prettify(), "{4,6,8}");
}

BOOST_AUTO_TEST_CASE(ShortCircuitCancelsWithoutRequestingTail)
{
    auto probe = std::make_shared<Probe>();
    std::vector<sol::object> values{
        lua::make_object(0), lua::make_object(2),
        lua::make_object(4), lua::make_object(6)};
    auto stream = Stream::make(std::make_unique<ProbeSource>(values, probe));

    Expression const expression = Map(Add(1)) | Filter(Gt(2)) | Each(Lt(5));
    sol::object const result = evaluate(
        lua::make_object(stream), expression, EvaluationPolicy::Lazy);

    BOOST_REQUIRE(result.is<bool>());
    BOOST_CHECK(!result.as<bool>());
    BOOST_CHECK_EQUAL(probe->pulls, 3U);
    BOOST_CHECK_EQUAL(probe->cancellations, 1U);
}

BOOST_AUTO_TEST_CASE(ConsumedSourceNilFailsBeforeAStageCanReplaceIt)
{
    Expression const replace_nil = Map(Null) | First;
    for (auto const policy : {EvaluationPolicy::Eager, EvaluationPolicy::Lazy})
    {
        for (auto const& expression : {Expression(First), replace_nil})
        {
            auto probe = std::make_shared<Probe>();
            std::vector<sol::object> values{
                lua::make_object(sol::nil), lua::make_object(42)};
            auto stream = Stream::make(std::make_unique<ProbeSource>(values, probe));

            auto const result = evaluate(lua::make_object(stream), expression, policy);
            BOOST_REQUIRE(result.is<error>());
            BOOST_CHECK_EQUAL(result.as<error>().what, "nil stream element");
            BOOST_CHECK_EQUAL(result.as<error>().where, "Stream");
            BOOST_CHECK_EQUAL(probe->pulls, 1U);
            BOOST_CHECK_EQUAL(probe->cancellations, 1U);
            BOOST_CHECK_EQUAL(probe->finishes, 0U);
        }
    }
}

BOOST_AUTO_TEST_CASE(ConsumedMapNilFailsBeforeAStageCanReplaceIt)
{
    Expression const make_nil = Map(Expression{});
    Expression const replace_nil = make_nil | Map(Null) | First;
    for (auto const policy : {EvaluationPolicy::Eager, EvaluationPolicy::Lazy})
    {
        for (auto const& expression : {make_nil | First, replace_nil})
        {
            auto probe = std::make_shared<Probe>();
            std::vector<sol::object> values{lua::make_object(1), lua::make_object(2)};
            auto stream = Stream::make(std::make_unique<ProbeSource>(values, probe));

            auto const result = evaluate(lua::make_object(stream), expression, policy);
            BOOST_REQUIRE(result.is<error>());
            BOOST_CHECK_EQUAL(result.as<error>().what, "nil stream element");
            BOOST_CHECK_EQUAL(result.as<error>().where, "Stream");
            BOOST_CHECK_EQUAL(probe->pulls, 1U);
            BOOST_CHECK_EQUAL(probe->cancellations, 1U);
            BOOST_CHECK_EQUAL(probe->finishes, 0U);
        }
    }
}

BOOST_AUTO_TEST_CASE(FirstAcceptsNullAndLeavesTailUnconsumed)
{
    for (auto const policy : {EvaluationPolicy::Eager, EvaluationPolicy::Lazy})
    {
        auto probe = std::make_shared<Probe>();
        std::vector<sol::object> values{
            lua::make_object(haikan::null{}), lua::make_object(sol::nil)};
        auto stream = Stream::make(std::make_unique<ProbeSource>(values, probe));

        auto const result = evaluate(lua::make_object(stream), First, policy);
        BOOST_CHECK(result.is<haikan::null>());
        BOOST_CHECK_EQUAL(probe->pulls, 1U);
        BOOST_CHECK_EQUAL(probe->cancellations, 1U);
    }
}

BOOST_AUTO_TEST_CASE(MaterializationRejectsNilElementsAndCancels)
{
    for (auto const policy : {EvaluationPolicy::Eager, EvaluationPolicy::Lazy})
    {
        for (Expression const& expression : {Expression(ToList), Expression(Id)})
        {
            auto probe = std::make_shared<Probe>();
            std::vector<sol::object> values{
                lua::make_object(42), lua::make_object(sol::nil), lua::make_object(43)};
            auto stream = Stream::make(std::make_unique<ProbeSource>(values, probe));

            sol::object const result = evaluate(lua::make_object(stream), expression, policy);
            BOOST_REQUIRE(result.is<error>());
            BOOST_CHECK_EQUAL(result.as<error>().what, "nil stream element");
            BOOST_CHECK_EQUAL(probe->pulls, 2U);
            BOOST_CHECK_EQUAL(probe->cancellations, 1U);
            BOOST_CHECK_EQUAL(probe->finishes, 0U);
        }
    }
}

BOOST_AUTO_TEST_CASE(MapNullPreservesCardinalityAcrossPolicies)
{
    Expression const expression = 3 | Arange | Map(Null) | ToList;
    for (auto const policy : {EvaluationPolicy::Eager, EvaluationPolicy::Lazy})
    {
        EvalContext context = EvalContext::make();
        Interpreter interpreter{lua::make_object(sol::nil), expression, context, policy};
        auto const result = interpreter.evaluate();
        BOOST_REQUIRE(result.get_type() == sol::type::table);
        auto const table = result.as<sol::table>();
        BOOST_REQUIRE_EQUAL(table.size(), 3U);
        for (std::size_t i = 1; i <= table.size(); ++i)
        {
            BOOST_CHECK(table.get<sol::object>(i).is<haikan::null>());
        }
        BOOST_CHECK_EQUAL(Expression(result).prettify(), "{null,null,null}");
        BOOST_CHECK(context.log.str().find("Map(Null) = {null,null,null}") != std::string::npos);
        auto const count = evaluate(result, Count(Eq(Null)), policy);
        BOOST_REQUIRE(count.is<lua_Integer>());
        BOOST_CHECK_EQUAL(count.as<lua_Integer>(), 3);
    }
}

BOOST_AUTO_TEST_CASE(FoldConsumesIncrementally)
{
    Expression const expression = 5 | Arange | Fold(Add);
    sol::object const result = evaluate(lua::make_object(sol::nil), expression);
    BOOST_REQUIRE(result.is<lua_Integer>());
    BOOST_CHECK_EQUAL(result.as<lua_Integer>(), 10);
}

BOOST_AUTO_TEST_CASE(FoldShortCircuitsOnInitialAccumulator)
{
    auto probe = std::make_shared<Probe>();
    std::vector<sol::object> values{
        lua::make_object(false), lua::make_object("must not be evaluated")};
    auto stream = Stream::make(std::make_unique<ProbeSource>(values, probe));

    sol::object const result = evaluate(
        lua::make_object(stream), Fold(And), EvaluationPolicy::Lazy);
    BOOST_REQUIRE(result.is<bool>());
    BOOST_CHECK(!result.as<bool>());
    BOOST_CHECK_EQUAL(probe->pulls, 1U);
    BOOST_CHECK_EQUAL(probe->cancellations, 1U);
}

BOOST_AUTO_TEST_CASE(ArangeStopsBeforeSignedOverflow)
{
    auto const maximum = (std::numeric_limits<lua_Integer>::max)();
    auto const minimum = (std::numeric_limits<lua_Integer>::min)();

    sol::table positive = lua::create_table(3, 0);
    positive[1] = maximum - 1;
    positive[2] = maximum;
    positive[3] = maximum;
    sol::object const ascending = evaluate(positive, Expression(Arange | ToList));
    BOOST_REQUIRE(ascending.get_type() == sol::type::table);
    BOOST_CHECK_EQUAL(ascending.as<sol::table>()[1].get<lua_Integer>(), maximum - 1);

    sol::table negative = lua::create_table(3, 0);
    negative[1] = minimum + 1;
    negative[2] = minimum;
    negative[3] = minimum;
    sol::object const descending = evaluate(negative, Expression(Arange | ToList));
    BOOST_REQUIRE(descending.get_type() == sol::type::table);
    BOOST_CHECK_EQUAL(descending.as<sol::table>()[1].get<lua_Integer>(), minimum + 1);
}

BOOST_AUTO_TEST_CASE(OnlySequenceCompatibleUserdataIsAdapted)
{
    sol::object const compatible = sol::make_object(
        lua::global_state(), std::vector<lua_Integer>{1, 2});
    sol::object const mapped = evaluate(
        compatible, Expression(Map(Add(1)) | ToList), EvaluationPolicy::Lazy);
    BOOST_CHECK_EQUAL(Expression(mapped).prettify(), "{2,3}");

    sol::object const incompatible = sol::make_object(
        lua::global_state(), NonSequenceUserdata{});
    sol::object const rejected = evaluate(
        incompatible, Expression(Map(Id) | ToList), EvaluationPolicy::Lazy);
    BOOST_REQUIRE(rejected.is<error>());
    BOOST_CHECK_EQUAL(rejected.as<error>().where, "Map");
}

BOOST_AUTO_TEST_CASE(EmptyStreamMaterializesAndEachIsTrue)
{
    sol::object const list = evaluate(
        lua::make_object(sol::nil), Expression(0 | Arange | ToList));
    BOOST_CHECK_EQUAL(Expression(list).prettify(), "{}");

    sol::object const each = evaluate(
        lua::make_object(sol::nil), Expression(0 | Arange | Each(Lt(5))));
    BOOST_REQUIRE(each.is<bool>());
    BOOST_CHECK(each.as<bool>());

    sol::table empty_table = lua::create_table(0, 0);
    auto empty_stream = Stream::make(empty_table);
    auto empty_consumer = empty_stream->claim();
    BOOST_REQUIRE(empty_consumer);
    BOOST_CHECK(!empty_consumer->pull());
    BOOST_CHECK(!empty_stream->claim());
}

BOOST_AUTO_TEST_CASE(EmptyEachReportsStreamValidationErrorsWithoutPulling)
{
    auto const check_error = [](sol::object const& result, char const* what, char const* where) {
        BOOST_REQUIRE(result.is<error>());
        BOOST_CHECK_EQUAL(result.as<error>().what, what);
        BOOST_CHECK_EQUAL(result.as<error>().where, where);
    };
    Expression const range_check = Arange | Each;
    Expression const staged_check = Map(Add(1)) | Each;
    sol::table zero_step = lua::create_table(3, 0);
    zero_step[1] = 0;
    zero_step[2] = 3;
    zero_step[3] = 0;

    for (auto const policy : {EvaluationPolicy::Eager, EvaluationPolicy::Lazy})
    {
        check_error(evaluate(lua::make_object("invalid"), range_check, policy),
                    "invalid operands", "Arange");
        check_error(evaluate(zero_step, range_check, policy),
                    "step cannot be zero", "Arange");

        auto probe = std::make_shared<Probe>();
        auto stream = Stream::make(std::make_unique<ProbeSource>(
            std::vector<sol::object>{lua::make_object(1)}, probe));
        auto const input = lua::make_object(stream);
        auto const valid = evaluate(input, Each, policy);
        BOOST_REQUIRE(valid.is<bool>());
        BOOST_CHECK(valid.as<bool>());
        check_error(evaluate(input, Each, policy), "stream already claimed", "Stream");
        check_error(evaluate(input, staged_check, policy), "stream already claimed", "Stream");
        check_error(evaluate(input, Add(1), policy), "stream already claimed", "Stream");
        BOOST_CHECK_EQUAL(probe->pulls, 0U);
        BOOST_CHECK_EQUAL(probe->cancellations, 1U);
    }
}

BOOST_AUTO_TEST_CASE(StageErrorCancelsUpstream)
{
    auto probe = std::make_shared<Probe>();
    std::vector<sol::object> values{lua::make_object("not a number")};
    auto stream = Stream::make(std::make_unique<ProbeSource>(values, probe));

    sol::object const result = evaluate(
        lua::make_object(stream), Expression(Map(Add(1)) | ToList));
    BOOST_CHECK(result.is<error>());
    BOOST_CHECK_EQUAL(probe->pulls, 1U);
    BOOST_CHECK_EQUAL(probe->cancellations, 1U);
}

BOOST_AUTO_TEST_CASE(MaterializationErrorSurvivesDownstreamKeywords)
{
    Expression const failing_map = 2 | Arange | Map(Div(0));
    Expression const inspect_operand{Expression::encodeNested(Keyword::IsErr, {failing_map})};
    for (auto const policy : {EvaluationPolicy::Eager, EvaluationPolicy::Lazy})
    {
        auto const nil = lua::make_object(sol::nil);
        auto const upstream = evaluate(nil, failing_map, policy);
        BOOST_REQUIRE(upstream.is<error>());
        auto const expected = upstream.as<error>();

        auto const result = evaluate(nil, failing_map | Reverse | First, policy);
        BOOST_REQUIRE(result.is<error>());
        BOOST_CHECK_EQUAL(result.as<error>().what, expected.what);
        BOOST_CHECK_EQUAL(result.as<error>().where, expected.where);

        auto const inspected = evaluate(nil, failing_map | Reverse | IsErr, policy);
        BOOST_REQUIRE(inspected.is<bool>());
        BOOST_CHECK(inspected.as<bool>());

        auto const recovered = evaluate(nil, failing_map | D(42) | Add(1), policy);
        BOOST_REQUIRE(recovered.is<lua_Integer>());
        BOOST_CHECK_EQUAL(recovered.as<lua_Integer>(), 43);

        for (auto const& expression : {D(failing_map), inspect_operand})
        {
            auto const operand = evaluate(lua::make_object(1), expression, policy);
            BOOST_REQUIRE(operand.is<error>());
            BOOST_CHECK_EQUAL(operand.as<error>().what, expected.what);
            BOOST_CHECK_EQUAL(operand.as<error>().where, expected.where);
        }
    }
}

BOOST_AUTO_TEST_CASE(StreamEvaluationRemainsLoggable)
{
    Expression const expression = 4 | Arange | Map(Add(1)) | ToList;
    EvalContext context = EvalContext::make();
    Interpreter interpreter{lua::make_object(sol::nil), expression, context};
    sol::object const result = interpreter.evaluate();

    BOOST_CHECK_EQUAL(Expression(result).prettify(), "{1,2,3,4}");
    BOOST_CHECK(context.log.str().find("Add(1)") != std::string::npos);
    BOOST_CHECK(context.log.str().find("ToList") != std::string::npos);
}

BOOST_AUTO_TEST_CASE(StreamLogsAreExactAcrossPoliciesAndBoundaries)
{
    auto const log = [](sol::object input, Expression const& expression,
                        EvaluationPolicy policy) {
        EvalContext context = EvalContext::make();
        Interpreter interpreter{std::move(input), expression, context, policy};
        interpreter.evaluate();
        return context.log.str();
    };

    std::string const nested_expected = R"(      ┌── 2 | Arange = {0,1}
      ├── 3 | Arange = {0,1,2}
   ┌── {2,3} | Map(Arange) = {{0,1},{0,1,2}}
   ├── {{0,1},{0,1,2}} | ToList = {{0,1},{0,1,2}}
□  {2,3} | Map(Arange) | ToList = {{0,1},{0,1,2}}
)";
    std::string const implicit_expected = R"(   ┌── 3 | Arange = {0,1,2}
   ├── {0,1,2} | Add(1) = Err
□  3 | Arange | Add(1) = Err
)";
    std::string const eager_error_expected = R"(   ┌── 2 | Arange = {0,1}
   │   ┌── 0 | Div(0) = Err
   ├── {0,1} | Map(Div(0)) = Err
   ├── Err | ToList = Err
□  2 | Arange | Map(Div(0)) | ToList = Err
)";
    std::string const lazy_error_expected = R"(   ┌── 2 | Arange = {0,...}
   │   ┌── 0 | Div(0) = Err
   ├── {0,...} | Map(Div(0)) = {...}
   ├── {...} | ToList = Err
□  2 | Arange | Map(Div(0)) | ToList = Err
)";
    std::string const eager_explicit_expected = R"(      ┌── 1 | Add(1) = 2
      ├── 2 | Add(1) = 3
      ├── 3 | Add(1) = 4
   ┌── {1,2,3} | Map(Add(1)) = {2,3,4}
   │   ┌── 2 | Lt(3) = true
   │   ├── 3 | Lt(3) = false
   ├── {2,3,4} | Each(Lt(3)) = false
□  {1,2,3} | Map(Add(1)) | Each(Lt(3)) = false
)";
    std::string const lazy_explicit_expected = R"(      ┌── 1 | Add(1) = 2
      ├── 2 | Add(1) = 3
   ┌── {1,2,...} | Map(Add(1)) = {2,3,...}
   │   ┌── 2 | Lt(3) = true
   │   ├── 3 | Lt(3) = false
   ├── {2,3,...} | Each(Lt(3)) = false
□  {1,2,...} | Map(Add(1)) | Each(Lt(3)) = false
)";

    for (auto const policy : {EvaluationPolicy::Eager, EvaluationPolicy::Lazy})
    {
        sol::table nested = lua::create_table(2, 0);
        nested[1] = 2;
        nested[2] = 3;
        BOOST_CHECK_EQUAL(log(nested, Expression(Map(Arange) | ToList), policy),
                          nested_expected);
        BOOST_CHECK_EQUAL(log(lua::make_object(3), Expression(Arange | Add(1)), policy),
                          implicit_expected);
        BOOST_CHECK_EQUAL(
            log(lua::make_object(2), Expression(Arange | Map(Div(0)) | ToList), policy),
            policy == EvaluationPolicy::Eager
                ? eager_error_expected : lazy_error_expected);

        sol::table explicit_values = lua::create_table(3, 0);
        explicit_values[1] = 1;
        explicit_values[2] = 2;
        explicit_values[3] = 3;
        BOOST_CHECK_EQUAL(
            log(lua::make_object(Stream::make(explicit_values)),
                Expression(Map(Add(1)) | Each(Lt(3))), policy),
            policy == EvaluationPolicy::Eager
                ? eager_explicit_expected : lazy_explicit_expected);
    }
}

BOOST_AUTO_TEST_CASE(EagerPolicyPreservesMaterializationBoundaries)
{
    auto probe = std::make_shared<Probe>();
    std::vector<sol::object> values{
        lua::make_object(0), lua::make_object(2),
        lua::make_object(4), lua::make_object(6)};
    auto stream = Stream::make(std::make_unique<ProbeSource>(values, probe));

    Expression const expression = Map(Add(1)) | Each(Lt(5));
    sol::object const result = evaluate(
        lua::make_object(stream), expression, EvaluationPolicy::Eager);

    BOOST_REQUIRE(result.is<bool>());
    BOOST_CHECK(!result.as<bool>());
    BOOST_CHECK_EQUAL(probe->pulls, 5U);
    BOOST_CHECK_EQUAL(probe->cancellations, 0U);
}

BOOST_AUTO_TEST_CASE(LazyPolicyShortCircuitsMaterializedInput)
{
    sol::table input = lua::create_table(3, 0);
    input[1] = 1;
    input[2] = 2;
    input[3] = "tail must not be evaluated";

    Expression const expression = Map(Add(1)) | Each(Lt(3));
    sol::object const lazy = evaluate(
        input, expression, EvaluationPolicy::Lazy);
    sol::object const eager = evaluate(
        input, expression, EvaluationPolicy::Eager);

    BOOST_REQUIRE(lazy.is<bool>());
    BOOST_CHECK(!lazy.as<bool>());
    BOOST_CHECK(eager.is<error>());
}

BOOST_AUTO_TEST_CASE(LazyResultBoundaryPreservesCollectionResultType)
{
    sol::table input = lua::create_table(3, 0);
    input[1] = 1;
    input[2] = 2;
    input[3] = 3;

    sol::object const result = evaluate(
        input, Expression(Map(Add(1)) | Filter(Gt(2))),
        EvaluationPolicy::Lazy);

    BOOST_REQUIRE(result.get_type() == sol::type::table);
    BOOST_CHECK_EQUAL(Expression(result).prettify(), "{3,4}");
}

BOOST_AUTO_TEST_CASE(CollectionAdapterIsZeroCopyAndReplayable)
{
    sol::table input = lua::create_table(2, 0);
    input[1] = 1;
    input[2] = 2;

    auto adapted = Stream::make(input);
    input[1] = 9;
    sol::object const adapted_first = evaluate(
        lua::make_object(adapted), First, EvaluationPolicy::Lazy);
    BOOST_CHECK_EQUAL(adapted_first.as<lua_Integer>(), 9);

    sol::object const first = evaluate(input, First, EvaluationPolicy::Lazy);
    sol::object const replay = evaluate(input, First, EvaluationPolicy::Lazy);
    BOOST_CHECK_EQUAL(first.as<lua_Integer>(), 9);
    BOOST_CHECK_EQUAL(replay.as<lua_Integer>(), 9);
}

BOOST_AUTO_TEST_CASE(ExplicitStreamRemainsSinglePass)
{
    sol::table input = lua::create_table(2, 0);
    input[1] = 1;
    input[2] = 2;
    auto stream = Stream::make(input);

    sol::object const first = evaluate(
        lua::make_object(stream), First, EvaluationPolicy::Lazy);
    sol::object const claimed = evaluate(
        lua::make_object(stream), First, EvaluationPolicy::Lazy);

    BOOST_CHECK_EQUAL(first.as<lua_Integer>(), 1);
    BOOST_REQUIRE(claimed.is<error>());
    BOOST_CHECK_EQUAL(claimed.as<error>().what, "stream already claimed");
}

BOOST_AUTO_TEST_CASE(LazyMaterializesBeforeBinaryOperator)
{
    auto probe = std::make_shared<Probe>();
    std::vector<sol::object> values{
        lua::make_object(1), lua::make_object(2)};
    auto stream = Stream::make(std::make_unique<ProbeSource>(values, probe));

    sol::object const result = evaluate(
        lua::make_object(stream), Add(1), EvaluationPolicy::Lazy);
    BOOST_CHECK(result.is<error>());
    BOOST_CHECK_EQUAL(probe->pulls, 3U);
    BOOST_CHECK_EQUAL(probe->finishes, 1U);
    BOOST_CHECK_EQUAL(probe->cancellations, 0U);
}

BOOST_AUTO_TEST_CASE(JuxtMaterializesBeforeDistributingBranches)
{
    sol::table input = lua::create_table(2, 0);
    input[1] = 7;
    input[2] = 8;

    sol::object const result = evaluate(
        lua::make_object(Stream::make(input)), Juxt(First, First),
        EvaluationPolicy::Lazy);
    BOOST_CHECK_EQUAL(Expression(result).prettify(), "{7,7}");
}

BOOST_AUTO_TEST_CASE(JuxtRejectsNilBranchesAndPreservesNull)
{
    auto const input = lua::create_table(0, 0);
    auto const nil = lua::make_object(sol::nil);
    Expression const nil_branch = Juxt(1, Id, 3);
    Expression const null_branch = Juxt(1, First, 3);
    for (auto const policy : {EvaluationPolicy::Eager, EvaluationPolicy::Lazy})
    {
        auto const failure = evaluate(nil, nil_branch, policy);
        BOOST_REQUIRE(failure.is<error>());
        BOOST_CHECK_EQUAL(failure.as<error>().what, "nil branch result");
        BOOST_CHECK_EQUAL(failure.as<error>().where, "Juxt");

        auto const result = evaluate(input, null_branch, policy);
        BOOST_CHECK_EQUAL(Expression(result).prettify(), "{1,null,3}");
    }
}

BOOST_AUTO_TEST_CASE(MissingKeywordResultsUseHaikanNull)
{
    auto const nil = lua::make_object(sol::nil);
    auto const empty = lua::create_table(0, 0);
    Expression const empty_first = 0 | Arange | First;
    Expression const empty_fold = 0 | Arange | Fold(Add);
    for (auto const policy : {EvaluationPolicy::Eager, EvaluationPolicy::Lazy})
    {
        BOOST_CHECK(evaluate(nil, empty_first, policy).is<haikan::null>());
        BOOST_CHECK(evaluate(nil, empty_fold, policy).is<haikan::null>());
        BOOST_CHECK(evaluate(nil, First, policy).is<haikan::null>());
        BOOST_CHECK(evaluate(empty, Last, policy).is<haikan::null>());
        BOOST_CHECK_EQUAL(Expression(evaluate(nil, ToList, policy)).prettify(), "{null}");
    }
}

BOOST_AUTO_TEST_CASE(NestedStreamResultsMaterializeBeforeStageResume)
{
    sol::table input = lua::create_table(2, 0);
    input[1] = 2;
    input[2] = 3;

    sol::object const result = evaluate(
        input, Expression(Map(Arange) | ToList), EvaluationPolicy::Lazy);
    BOOST_CHECK_EQUAL(Expression(result).prettify(), "{{0,1},{0,1,2}}");
}

BOOST_AUTO_TEST_CASE(NestedMaterializationErrorCancelsSuspendedConsumers)
{
    Expression const failing_child = 1 | Arange | Map(Expression{});
    for (auto const policy : {EvaluationPolicy::Eager, EvaluationPolicy::Lazy})
    {
        for (auto const& expression : {Count(failing_child), Each(failing_child), Fold(failing_child)})
        {
            auto probe = std::make_shared<Probe>();
            auto stream = Stream::make(std::make_unique<ProbeSource>(
                std::vector<sol::object>{
                    lua::make_object(1), lua::make_object(2), lua::make_object(3)}, probe));

            auto const result = evaluate(lua::make_object(stream), expression, policy);
            BOOST_REQUIRE(result.is<error>());
            BOOST_CHECK_EQUAL(result.as<error>().what, "nil stream element");
            BOOST_CHECK_EQUAL(probe->cancellations, 1U);
            BOOST_CHECK_EQUAL(probe->finishes, 0U);
        }
    }
}

BOOST_AUTO_TEST_CASE(DerivingPipelineTransfersConsumptionRights)
{
    sol::table input = lua::create_table(1, 0);
    input[1] = 1;
    auto base = Stream::make(input);
    Expression const stage = Add(1);
    auto derived = base->with_stage(
        stage.encoding_view(), 0,
        [](sol::object& element, sol::object& result) {
            element = std::move(result);
            return true;
        }, false);

    BOOST_CHECK(base->stages().empty());
    BOOST_CHECK_EQUAL(derived->stages().size(), 1U);
    BOOST_CHECK(!base->claim());
    auto consumer = derived->claim();
    BOOST_REQUIRE(consumer);
    BOOST_CHECK(!derived->claim());
    BOOST_CHECK(consumer->pull());
    static_assert(!std::is_copy_constructible<Stream>::value, "Stream is move-only");
    static_assert(std::is_move_constructible<Stream>::value, "Stream is movable");
}

BOOST_AUTO_TEST_CASE(SourceIsFinalizedOnEosAndCancelledOnDestruction)
{
    auto exhausted_probe = std::make_shared<Probe>();
    {
        std::vector<sol::object> values{lua::make_object(1)};
        auto stream = Stream::make(
            std::make_unique<ProbeSource>(values, exhausted_probe));
        auto consumer = stream->claim();
        BOOST_CHECK(consumer->pull());
        BOOST_CHECK(!consumer->pull());
    }
    BOOST_CHECK_EQUAL(exhausted_probe->finishes, 1U);
    BOOST_CHECK_EQUAL(exhausted_probe->cancellations, 0U);

    auto abandoned_probe = std::make_shared<Probe>();
    {
        std::vector<sol::object> values{lua::make_object(1)};
        auto stream = Stream::make(
            std::make_unique<ProbeSource>(values, abandoned_probe));
        auto consumer = stream->claim();
        BOOST_CHECK(!stream->claim());
        BOOST_CHECK_EQUAL(abandoned_probe->cancellations, 0U);
        consumer.reset();
        BOOST_CHECK_EQUAL(abandoned_probe->cancellations, 1U);
    }
    BOOST_CHECK_EQUAL(abandoned_probe->finishes, 0U);
    BOOST_CHECK_EQUAL(abandoned_probe->cancellations, 1U);
}

BOOST_AUTO_TEST_SUITE_END()
