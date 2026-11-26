#include <cstdint>
#include "haikan/null.hpp"

#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"

namespace haikan {
namespace impl {

template <> void Interpreter::Evaluate<Keyword::Fold>(Interpreter::Stack& stack)
{
    auto& frame = stack.front();
    auto const short_circuits = [&frame](sol::object const& value) {
        if (!value.is<bool>())
        {
            return false;
        }
        auto const operation = frame.expr.child(0).opcode();
        return (operation == Keyword::And && !value.as<bool>())
            || (operation == Keyword::Or && value.as<bool>());
    };

    if (!frame.stream.consumer)
    {
        frame.stream.consumer = Stream::make_and_claim(register_);
        if (!frame.stream.consumer)
        {
            register_ = lua::make_object(error("invalid operands", "Fold"));
            frame.continuation = &Interpreter::OnReturn;
            return;
        }
    }
    else if (frame.stream.waiting_consumer)
    {
        frame.stream.waiting_consumer = false;
        if (register_.is<error>())
        {
            frame.stream.consumer->cancel();
            frame.continuation = &Interpreter::OnReturn;
            return;
        }
        frame.args.lhs = register_;

        if (short_circuits(register_))
        {
            frame.stream.consumer->cancel();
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
        register_ = frame.args.resolved ? frame.args.lhs : lua::make_object(haikan::null{});
        frame.continuation = &Interpreter::OnReturn;
        return;
    }

    if (!frame.args.resolved)
    {
        frame.args.lhs = register_;
        frame.args.resolved = true;
        if (short_circuits(frame.args.lhs))
        {
            frame.stream.consumer->cancel();
            frame.continuation = &Interpreter::OnReturn;
        }
        return;
    }

    sol::table args = lua::create_table(2, 0);
    args[1] = frame.args.lhs;
    args[2] = register_;
    register_ = args;
    frame.stream.waiting_consumer = true;
    frame.continuation = &Interpreter::OnResumeFrame;
    stack.push_front(Frame(frame.expr.child(0)));
}

} // namespace impl
} // namespace haikan
