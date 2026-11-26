#include <cstdint>
#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"

namespace haikan {
namespace impl {

template <> void Interpreter::Evaluate<Keyword::Pipe>(Interpreter::Stack& stack)
{
    auto& frame = stack.front();
    auto const child = frame.expr.child(frame.internal_state_index);
    if (!child.empty())
    {
        ++frame.internal_state_index;
        frame.continuation = &Interpreter::OnResumeFrame;
        stack.push_front(Frame(child));
    }
    else
    {
        frame.continuation = &Interpreter::OnReturn;
    }
}

} // namespace impl
} // namespace haikan
