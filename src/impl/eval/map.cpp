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

void OnStreamCountPredicate(Interpreter::Execution& exec)
{
    if (!exec.ResumeValue(&OnStreamCountPredicate, &Interpreter::OnStreamFail))
    {
        return;
    }

    auto& frame = exec.frame();
    sol::object predicate = to_predicate(exec.result(), "Count");
    if (predicate.is<error>())
    {
        exec.result() = std::move(predicate);
        frame.continuation = &Interpreter::OnStreamFail;
        return;
    }

    if (predicate.as<bool>())
    {
        ++frame.index;
    }
    frame.continuation = &Interpreter::OnStreamPullSource;
}

void OnStreamCountValue(Interpreter::Execution& exec)
{
    exec.PushChild(Interpreter::Frame(exec.frame().expr.child(0)), &OnStreamCountPredicate);
}

void OnStreamCountEnd(Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    exec.result() = lua::make_object(frame.index);
    frame.continuation = &Interpreter::OnReturn;
}

void OnStreamEachPredicate(Interpreter::Execution& exec)
{
    if (!exec.ResumeValue(&OnStreamEachPredicate, &Interpreter::OnStreamFail))
    {
        return;
    }

    auto& frame = exec.frame();
    sol::object predicate = to_predicate(exec.result(), "Each");
    if (predicate.is<error>())
    {
        exec.result() = std::move(predicate);
        frame.continuation = &Interpreter::OnStreamFail;
        return;
    }
    if (!predicate.as<bool>())
    {
        frame.stream.consumer->cancel();
        exec.result() = lua::make_object(false);
        frame.continuation = &Interpreter::OnReturn;
        return;
    }
    frame.continuation = &Interpreter::OnStreamPullSource;
}

void OnStreamEachValue(Interpreter::Execution& exec)
{
    exec.PushChild(Interpreter::Frame(exec.frame().expr.child(0)), &OnStreamEachPredicate);
}

void OnStreamEachEnd(Interpreter::Execution& exec)
{
    exec.result() = lua::make_object(true);
    exec.frame().continuation = &Interpreter::OnReturn;
}

} // namespace

template <> void Evaluate<Keyword::Map>(Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    auto const child = frame.expr.child(0);

    if (HAIKAN_UNLIKELY(child.empty()))
    {
        exec.result() = lua::create_table(0, 0);
    }
    else if (auto stream = Stream::make(exec.result()))
    {
        stream = stream->with_stage(
            child, frame.logging.depth_offset + child.depth_offset(),
            [](sol::object& element, sol::object& result) {
            element = std::move(result);
            return true;
        }, exec.policy() == EvaluationPolicy::Lazy && frame.logging.log.stack);
        frame.logging.deferred_children = stream->stages().back().log.stack;
        exec.result() = lua::make_object(std::move(stream));
    }
    else
    {
        exec.result() = lua::make_object(error("invalid operands", "Map"));
    }
    frame.continuation = &Interpreter::OnReturn;
}

template <> void Evaluate<Keyword::Filter>(Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    auto const child = frame.expr.child(0);

    if (HAIKAN_UNLIKELY(child.empty()))
    {
        exec.result() = lua::create_table(0, 0);
    }
    else if (auto stream = Stream::make(exec.result()))
    {
        stream = stream->with_stage(
            child, frame.logging.depth_offset + child.depth_offset(),
            [](sol::object&, sol::object& predicate) {
            predicate = to_predicate(std::move(predicate), "Filter");
            return !predicate.is<error>() && predicate.as<bool>();
        }, exec.policy() == EvaluationPolicy::Lazy && frame.logging.log.stack);
        frame.logging.deferred_children = stream->stages().back().log.stack;
        exec.result() = lua::make_object(std::move(stream));
    }
    else
    {
        exec.result() = lua::make_object(error("invalid operands", "Filter"));
    }
    frame.continuation = &Interpreter::OnReturn;
}

template <> void Evaluate<Keyword::Count>(Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    if (HAIKAN_UNLIKELY(frame.expr.child(0).empty()))
    {
        frame.continuation = &OnStreamCountEnd;
        return;
    }

    frame.stream.consumer = Stream::make_and_claim(exec.result());
    if (!frame.stream.consumer)
    {
        exec.result() = lua::make_object(error("invalid operands", "Count"));
        frame.continuation = &Interpreter::OnReturn;
        return;
    }
    exec.RequestElement<&OnStreamCountValue, &OnStreamCountEnd>();
}

template <> void Evaluate<Keyword::Each>(Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    frame.stream.consumer = Stream::make_and_claim(exec.result());
    if (!frame.stream.consumer)
    {
        exec.result() = lua::make_object(error("invalid operands", "Each"));
        frame.continuation = &Interpreter::OnReturn;
        return;
    }

    if (HAIKAN_UNLIKELY(frame.expr.child(0).empty()))
    {
        frame.stream.consumer->cancel();
        frame.continuation = &OnStreamEachEnd;
        return;
    }
    exec.RequestElement<&OnStreamEachValue, &OnStreamEachEnd>();
}

} // namespace eval

} // namespace impl
} // namespace haikan
