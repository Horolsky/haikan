#include <cstdint>
#include "haikan/null.hpp"

#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"

namespace haikan {
namespace impl {

namespace eval {

namespace {

Interpreter::Transition OnStreamFoldValue;

void OnStreamFoldEnd(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    exec.result() = std::move(frame.value);
    exec.Next(&Interpreter::OnReturn);
}

void OnStreamFoldEmpty(Interpreter::StepToken, Interpreter::Execution& exec)
{
    exec.result() = lua::make_object(haikan::null{});
    exec.Next(&Interpreter::OnReturn);
}

void OnStreamFoldAccumulate(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    frame.value = exec.result();
    if (exec.result().is<bool>())
    {
        auto const operation = frame.expr.child(0).opcode();
        bool const value = exec.result().as<bool>();
        if ((operation == Keyword::And && !value) || (operation == Keyword::Or && value))
        {
            frame.stream.consumer->cancel();
            exec.Next(&Interpreter::OnReturn);
            return;
        }
    }
    exec.RequestElement<&OnStreamFoldValue, &OnStreamFoldEnd>();
}

void OnStreamFoldResult(Interpreter::StepToken, Interpreter::Execution& exec)
{
    if (exec.ResumeValue(&OnStreamFoldResult, &Interpreter::OnStreamFail) == TransitionResult::Ready)
    {
        exec.Next(&OnStreamFoldAccumulate);
    }
}

void OnStreamFoldValue(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    sol::table args = lua::create_table(2, 0);
    args[1] = frame.value;
    args[2] = exec.result();
    exec.result() = args;
    exec.Push(Interpreter::Frame(frame.expr.child(0)), &OnStreamFoldResult);
}

} // namespace

template <> void OnEvaluate<Keyword::Fold>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    if (!frame.expr.child(0).empty())
    {
        frame.stream.consumer = Stream::make_and_claim(exec.result());
    }
    if (!frame.stream.consumer)
    {
        exec.result() = lua::make_object(error("invalid operands", "Fold"));
        exec.Next(&Interpreter::OnReturn);
        return;
    }
    exec.RequestElement<&OnStreamFoldAccumulate, &OnStreamFoldEmpty>();
}

} // namespace eval

} // namespace impl
} // namespace haikan
