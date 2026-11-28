#include <cstdint>
#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"

namespace haikan {
namespace impl {

namespace eval {

namespace {

Interpreter::Transition OnJuxtNext;

void OnJuxtBranch(Interpreter::StepToken, Interpreter::Execution& exec)
{
    if (exec.ResumeValue(&OnJuxtBranch) == TransitionResult::Scheduled)
    {
        return;
    }

    auto& frame = exec.frame();
    if (exec.result() == sol::nil)
    {
        exec.result() = lua::make_object(error("nil branch result", "Juxt"));
        exec.Next(&Interpreter::OnReturn);
        return;
    }
    sol::object saved = frame.value.as<sol::table>()[2];
    saved.as<sol::table>()[frame.index] = exec.result();
    exec.Next(&OnJuxtNext);
}

void OnJuxtNext(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    auto const child = frame.expr.child(frame.index);
    if (!child.empty())
    {
        // Every branch receives the original input.
        exec.result() = frame.value.as<sol::table>()[1];
        ++frame.index;
        exec.Push(Interpreter::Frame(child), &OnJuxtBranch);
    }
    else
    {
        // All branches completed.
        exec.result() = frame.value.as<sol::table>()[2];
        exec.Next(&Interpreter::OnReturn);
    }
}

} // namespace

template <> void OnEvaluate<Keyword::Juxt>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    sol::table args = lua::create_table(2, 0);
    args[1] = exec.result();
    args[2] = lua::create_table(frame.expr.arity(), 0);
    // The VM materializes single-pass input before entering Juxt.
    // Each branch can replay that same input independently.
    frame.value = args;
    exec.Next(&OnJuxtNext);
}

} // namespace eval

} // namespace impl
} // namespace haikan
