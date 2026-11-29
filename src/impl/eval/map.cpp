#include <cstdint>
#include <utility>

#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"
#include "haikan/impl/operator_table.hpp"

namespace haikan {
namespace impl {
namespace {

sol::object to_predicate(sol::object predicate, char const* keyword)
{
    if (predicate.is<bool>())
    {
        return predicate;
    }

    return OperatorRegistry::get(predicate)
        .map([&](OperatorTable op) { return op.apply(Keyword::Bool, predicate); })
        .value_or_eval([keyword] {
            return lua::make_object(error("invalid operands", keyword));
        });
}

} // namespace

namespace eval {

namespace {

void OnStreamCountPredicate(Interpreter::StepToken, Interpreter::Execution& exec)
{
    if (exec.ResumeValue(&OnStreamCountPredicate, &Interpreter::OnStreamFail) == TransitionResult::Scheduled)
    {
        return;
    }

    auto& frame = exec.frame();
    sol::object predicate = to_predicate(exec.result(), "Count");
    if (predicate.is<error>())
    {
        exec.result() = std::move(predicate);
        exec.Next(&Interpreter::OnStreamFail);
        return;
    }

    if (predicate.as<bool>())
    {
        ++frame.index;
    }
    exec.Next(&Interpreter::OnStreamPullSource);
}

void OnStreamCountValue(Interpreter::StepToken, Interpreter::Execution& exec)
{
    exec.Push(Interpreter::Frame(exec.frame().expr.child(0)), &OnStreamCountPredicate);
}

void OnStreamCountEnd(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    exec.result() = lua::make_object(frame.index);
    exec.Next(&Interpreter::OnReturn);
}

void OnStreamEachPredicate(Interpreter::StepToken, Interpreter::Execution& exec)
{
    if (exec.ResumeValue(&OnStreamEachPredicate, &Interpreter::OnStreamFail) == TransitionResult::Scheduled)
    {
        return;
    }

    auto& frame = exec.frame();
    sol::object predicate = to_predicate(exec.result(), "Each");
    if (predicate.is<error>())
    {
        exec.result() = std::move(predicate);
        exec.Next(&Interpreter::OnStreamFail);
        return;
    }
    if (!predicate.as<bool>())
    {
        frame.stream.consumer->cancel();
        exec.result() = lua::make_object(false);
        exec.Next(&Interpreter::OnReturn);
        return;
    }
    exec.Next(&Interpreter::OnStreamPullSource);
}

void OnStreamEachValue(Interpreter::StepToken, Interpreter::Execution& exec)
{
    exec.Push(Interpreter::Frame(exec.frame().expr.child(0)), &OnStreamEachPredicate);
}

void OnStreamEachEnd(Interpreter::StepToken, Interpreter::Execution& exec)
{
    exec.result() = lua::make_object(true);
    exec.Next(&Interpreter::OnReturn);
}

} // namespace

template <> void OnEvaluate<Keyword::Map>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    auto const child = frame.expr.child(0);

    if (HAIKAN_UNLIKELY(child.empty()))
    {
        exec.result() = lua::make_object(error("invalid operands", "Map"));
    }
    else if (auto stream = Stream::make(exec.result()))
    {
        stream = stream->with_stage(
            child, frame.logging.depth_offset + child.depth_offset(),
            [](sol::object& element, sol::object& result) {
            element = std::move(result);
            return true;
        }, frame.logging.log.stack != nullptr);
        frame.logging.deferred_children = stream->stages().back().log.stack;
        exec.result() = lua::make_object(std::move(stream));
    }
    else
    {
        exec.result() = lua::make_object(error("invalid operands", "Map"));
    }
    exec.Next(&Interpreter::OnReturn);
}

template <> void OnEvaluate<Keyword::Filter>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    auto const child = frame.expr.child(0);

    if (HAIKAN_UNLIKELY(child.empty()))
    {
        exec.result() = lua::make_object(error("invalid operands", "Filter"));
    }
    else if (auto stream = Stream::make(exec.result()))
    {
        stream = stream->with_stage(
            child, frame.logging.depth_offset + child.depth_offset(),
            [](sol::object&, sol::object& predicate) {
            predicate = to_predicate(std::move(predicate), "Filter");
            return !predicate.is<error>() && predicate.as<bool>();
        }, frame.logging.log.stack != nullptr);
        frame.logging.deferred_children = stream->stages().back().log.stack;
        exec.result() = lua::make_object(std::move(stream));
    }
    else
    {
        exec.result() = lua::make_object(error("invalid operands", "Filter"));
    }
    exec.Next(&Interpreter::OnReturn);
}

template <> void OnEvaluate<Keyword::Count>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    if (HAIKAN_UNLIKELY(frame.expr.child(0).empty()))
    {
        if (exec.result().is<std::shared_ptr<Stream>>() || is_materialized_sequence(exec.result()))
        {
            exec.Next(&OnStreamCountEnd);
        }
        else
        {
            exec.result() = lua::make_object(error("invalid operands", "Count"));
            exec.Next(&Interpreter::OnReturn);
        }
        return;
    }

    frame.stream.consumer = Stream::make_and_claim(exec.result());
    if (!frame.stream.consumer)
    {
        exec.result() = lua::make_object(error("invalid operands", "Count"));
        exec.Next(&Interpreter::OnReturn);
        return;
    }
    exec.RequestElement<&OnStreamCountValue, &OnStreamCountEnd>();
}

template <> void OnEvaluate<Keyword::Each>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    frame.stream.consumer = Stream::make_and_claim(exec.result());
    if (!frame.stream.consumer)
    {
        exec.result() = lua::make_object(error("invalid operands", "Each"));
        exec.Next(&Interpreter::OnReturn);
        return;
    }

    if (HAIKAN_UNLIKELY(frame.expr.child(0).empty()))
    {
        frame.stream.consumer->cancel();
        exec.Next(&OnStreamEachEnd);
        return;
    }
    exec.RequestElement<&OnStreamEachValue, &OnStreamEachEnd>();
}

} // namespace eval

} // namespace impl
} // namespace haikan
