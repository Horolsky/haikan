#include <cstdint>
#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"

namespace haikan {
namespace impl {

template <> void Interpreter::Evaluate<Keyword::Juxt>(Interpreter::Stack& stack)
{
    auto& frame = stack.front();

    if (frame.internal_state_index == 0)
    {
        sol::table args = lua::create_table(2, 0);
        args[1] = register_;
        args[2] = lua::create_table(frame.expr.arity(), 0);
        // The VM materializes single-pass input before entering Juxt.
        // Each branch can replay that same input independently.
        frame.value = args;
    }
    else
    {
        // Collect result of the previously evaluated branch.
        if (register_ == sol::nil)
        {
            register_ = lua::make_object(error("nil branch result", "Juxt"));
            frame.continuation = &Interpreter::OnReturn;
            return;
        }
        sol::object saved = frame.value.as<sol::table>()[2];
        saved.as<sol::table>()[frame.internal_state_index] = register_;
    }

    auto const child = frame.expr.child(frame.internal_state_index);
    if (!child.empty())
    {
        // Every branch receives the original input.
        register_ = frame.value.as<sol::table>()[1];
        frame.continuation = &Interpreter::OnResumeFrame;
        ++frame.internal_state_index;
        stack.push_front(Frame(child));
    }
    else
    {
        // All branches completed.
        register_ = frame.value.as<sol::table>()[2];
        frame.continuation = &Interpreter::OnReturn;
    }
}

} // namespace impl
} // namespace haikan
