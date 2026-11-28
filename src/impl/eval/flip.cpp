#include <cstdint>
#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"
#include "haikan/null.hpp"

namespace haikan {
namespace impl {
namespace eval {

namespace {

void OnFlipApply(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    auto const child = frame.expr.child(0);
    Encoding operand_expr(child.opcode(), {Encoding(frame.value)});
    auto const depth_offset = child.depth_offset();
    for (auto& depth : operand_expr.depths_)
    {
        depth += depth_offset;
    }
    frame.value = lua::make_object(sol::nil);
    exec.Push(Interpreter::Frame(std::move(operand_expr)), &Interpreter::OnReturnChild);
}

void OnFlipOperand(Interpreter::StepToken, Interpreter::Execution& exec)
{
    if (exec.ResumeValue(&OnFlipOperand) == TransitionResult::Ready)
    {
        exec.Next(&OnFlipApply);
    }
}

} // namespace

template <> void OnEvaluate<Keyword::Flip>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    auto const child = frame.expr.child(0);
    frame.value = std::exchange(exec.result(), lua::make_object(sol::nil));
    if (!child.child(0).empty())
    {
        exec.Push(Interpreter::Frame(child.child(0)), &OnFlipOperand);
        return;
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
        exec.result() = args[2];
        frame.value = args[1];
    }
    exec.Next(&OnFlipApply);
}

} // namespace eval


} // namespace impl
} // namespace haikan
