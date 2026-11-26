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

template <> void Interpreter::Evaluate<Keyword::Map>(Interpreter::Stack& stack)
{
    auto& frame = stack.front();
    auto const child = frame.expr.child(0);

    if (HAIKAN_UNLIKELY(child.empty()))
    {
        register_ = lua::create_table(0, 0);
    }
    else if (auto stream = Stream::make(register_))
    {
        stream = stream->with_stage(
            child, frame.logging.depth_offset + child.depth_offset(),
            [](sol::object& element, sol::object& result) {
            element = std::move(result);
            return true;
        }, policy_ == EvaluationPolicy::Lazy && frame.logging.log.stack);
        frame.logging.deferred_children = stream->stages().back().log.stack;
        register_ = lua::make_object(std::move(stream));
    }
    else
    {
        register_ = lua::make_object(error("invalid operands", "Map"));
    }
    frame.continuation = &Interpreter::OnReturn;
}

template <> void Interpreter::Evaluate<Keyword::Filter>(Interpreter::Stack& stack)
{
    auto& frame = stack.front();
    auto const child = frame.expr.child(0);

    if (HAIKAN_UNLIKELY(child.empty()))
    {
        register_ = lua::create_table(0, 0);
    }
    else if (auto stream = Stream::make(register_))
    {
        stream = stream->with_stage(
            child, frame.logging.depth_offset + child.depth_offset(),
            [](sol::object&, sol::object& predicate) {
            predicate = to_predicate(std::move(predicate), "Filter");
            return !predicate.is<error>() && predicate.as<bool>();
        }, policy_ == EvaluationPolicy::Lazy && frame.logging.log.stack);
        frame.logging.deferred_children = stream->stages().back().log.stack;
        register_ = lua::make_object(std::move(stream));
    }
    else
    {
        register_ = lua::make_object(error("invalid operands", "Filter"));
    }
    frame.continuation = &Interpreter::OnReturn;
}

template <> void Interpreter::Evaluate<Keyword::Count>(Interpreter::Stack& stack)
{
    auto& frame = stack.front();
    auto const child = frame.expr.child(0);

    if (HAIKAN_UNLIKELY(child.empty()))
    {
        register_ = lua::make_object(std::size_t{0});
        frame.continuation = &Interpreter::OnReturn;
        return;
    }

    if (!frame.stream.consumer)
    {
        frame.stream.consumer = Stream::make_and_claim(register_);
        frame.args.lhs = lua::make_object(std::size_t{0});
        if (!frame.stream.consumer)
        {
            register_ = lua::make_object(error("invalid operands", "Count"));
            frame.continuation = &Interpreter::OnReturn;
            return;
        }
    }
    else if (frame.stream.waiting_consumer)
    {
        frame.stream.waiting_consumer = false;
        sol::object predicate = to_predicate(register_, "Count");
        if (predicate.is<error>())
        {
            frame.stream.consumer->cancel();
            register_ = predicate;
            frame.continuation = &Interpreter::OnReturn;
            return;
        }
        if (predicate.as<bool>())
        {
            frame.args.lhs = lua::make_object(frame.args.lhs.as<std::size_t>() + 1);
        }
    }

    PullStatus const status = Pull(frame);
    if (status == PullStatus::Pending)
    {
        return;
    }
    if (status == PullStatus::Error)
    {
        frame.continuation = &Interpreter::OnReturn;
        return;
    }
    if (status == PullStatus::End)
    {
        register_ = frame.args.lhs;
        frame.continuation = &Interpreter::OnReturn;
        return;
    }

    frame.stream.waiting_consumer = true;
    frame.continuation = &Interpreter::OnResumeFrame;
    stack.push_front(Frame(child));
}

template <> void Interpreter::Evaluate<Keyword::Each>(Interpreter::Stack& stack)
{
    auto& frame = stack.front();
    auto const child = frame.expr.child(0);

    if (!frame.stream.consumer)
    {
        frame.stream.consumer = Stream::make_and_claim(register_);
        if (!frame.stream.consumer)
        {
            register_ = lua::make_object(error("invalid operands", "Each"));
            frame.continuation = &Interpreter::OnReturn;
            return;
        }
    }

    if (HAIKAN_UNLIKELY(child.empty()))
    {
        frame.stream.consumer->cancel();
        register_ = lua::make_object(true);
        frame.continuation = &Interpreter::OnReturn;
        return;
    }

    if (frame.stream.waiting_consumer)
    {
        frame.stream.waiting_consumer = false;
        sol::object predicate = to_predicate(register_, "Each");
        if (predicate.is<error>())
        {
            frame.stream.consumer->cancel();
            register_ = predicate;
            frame.continuation = &Interpreter::OnReturn;
            return;
        }
        if (!predicate.as<bool>())
        {
            frame.stream.consumer->cancel();
            register_ = lua::make_object(false);
            frame.continuation = &Interpreter::OnReturn;
            return;
        }
    }

    PullStatus const status = Pull(frame);
    if (status == PullStatus::Pending)
    {
        return;
    }
    if (status == PullStatus::Error)
    {
        frame.continuation = &Interpreter::OnReturn;
        return;
    }
    if (status == PullStatus::End)
    {
        register_ = lua::make_object(true);
        frame.continuation = &Interpreter::OnReturn;
        return;
    }

    frame.stream.waiting_consumer = true;
    frame.continuation = &Interpreter::OnResumeFrame;
    stack.push_front(Frame(child));
}

} // namespace impl
} // namespace haikan
