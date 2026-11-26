#include <cstdint>
#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"
#include "haikan/null.hpp"

namespace haikan {
namespace impl {

template <> void Interpreter::Evaluate<Keyword::Flip>(Interpreter::Stack& stack)
{
    auto& frame = stack.front();
    auto const child = frame.expr.child(0);
    auto dispatch_flipped = [&]
    {
        Encoding operand_expr(child.opcode(), {Encoding(frame.value)});
        auto const depth_offset = child.depth_offset();
        for (auto& depth : operand_expr.depths_)
        {
            depth += depth_offset;
        }
        frame.value = lua::make_object(sol::nil);
        frame.internal_state_index = 2;
        frame.continuation = &Interpreter::OnResumeFrame;
        stack.push_front(Frame(std::move(operand_expr)));
    };

    switch (frame.internal_state_index)
    {
    case 0:
    {
        frame.value = std::exchange(register_, lua::make_object(sol::nil));
        if (!child.child(0).empty())
        {
            frame.internal_state_index = 1;
            frame.continuation = &Interpreter::OnResumeFrame;
            stack.push_front(Frame(child.child(0)));
            break;
        }

        auto const value_type = frame.value.get_type();
        auto const is_expression = value_type == sol::type::table
            && frame.value.as<sol::table>()["keywords"] != sol::nil;
        if (!is_expression
            && (value_type == sol::type::table
                || (value_type == sol::type::userdata
                    && !frame.value.is<haikan::null>()
                    && !frame.value.is<error>())))
        {
            sol::table const args = frame.value.as<sol::table>();
            register_ = args[2];
            frame.value = args[1];
        }
        dispatch_flipped();
        break;
    }

    case 1:
        dispatch_flipped();
        break;

    case 2:
        frame.continuation = &Interpreter::OnReturn;
        break;
    }
}


} // namespace impl
} // namespace haikan
