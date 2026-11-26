#include <cstdint>
#include "haikan/null.hpp"

#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"

namespace haikan {
namespace impl {

namespace eval {

namespace {

void OnStreamFoldValue(Interpreter::Execution& exec);

void OnStreamFoldEnd(Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    exec.result() = std::move(frame.value);
    frame.continuation = &Interpreter::OnReturn;
}

void OnStreamFoldEmpty(Interpreter::Execution& exec)
{
    exec.result() = lua::make_object(haikan::null{});
    exec.frame().continuation = &Interpreter::OnReturn;
}

void ContinueFold(Interpreter::Execution& exec)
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
            frame.continuation = &Interpreter::OnReturn;
            return;
        }
    }
    exec.RequestElement<&OnStreamFoldValue, &OnStreamFoldEnd>();
}

void OnStreamFoldResult(Interpreter::Execution& exec)
{
    if (exec.ResumeValue(&OnStreamFoldResult, &Interpreter::OnStreamFail))
    {
        ContinueFold(exec);
    }
}

void OnStreamFoldValue(Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    sol::table args = lua::create_table(2, 0);
    args[1] = frame.value;
    args[2] = exec.result();
    exec.result() = args;
    exec.PushChild(Interpreter::Frame(frame.expr.child(0)), &OnStreamFoldResult);
}

void OnStreamFoldFirst(Interpreter::Execution& exec)
{
    ContinueFold(exec);
}

} // namespace

template <> void Evaluate<Keyword::Fold>(Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    frame.stream.consumer = Stream::make_and_claim(exec.result());
    if (!frame.stream.consumer)
    {
        exec.result() = lua::make_object(error("invalid operands", "Fold"));
        frame.continuation = &Interpreter::OnReturn;
        return;
    }
    exec.RequestElement<&OnStreamFoldFirst, &OnStreamFoldEmpty>();
}

} // namespace eval

} // namespace impl
} // namespace haikan
