#include <cstdint>
#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"

namespace haikan {
namespace impl {

namespace eval {

namespace {

void OnPipeNext(Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    auto const child = frame.expr.child(frame.index);
    if (!child.empty())
    {
        ++frame.index;
        exec.PushChild(Interpreter::Frame(child), &OnPipeNext);
    }
    else
    {
        frame.continuation = &Interpreter::OnReturn;
    }
}

} // namespace

template <> void Evaluate<Keyword::Pipe>(Interpreter::Execution& exec)
{
    exec.frame().continuation = &OnPipeNext;
}

} // namespace eval

} // namespace impl
} // namespace haikan
