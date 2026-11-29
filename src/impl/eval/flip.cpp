#include <cstdint>
#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"

namespace haikan {
namespace impl {
namespace eval {

namespace {

void OnFlipApply(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    auto const child = frame.expr.child(0);
    sol::object failure;
    Encoding operand(frame.value, &failure);
    if (failure.valid() || operand.empty())
    {
        exec.result() = failure.valid()
            ? std::move(failure)
            : lua::make_object(error("invalid operands", "Flip"));
        exec.Next(&Interpreter::OnReturn);
        return;
    }
    Encoding operand_expr(child.opcode());
    operand_expr.append_to_root(EncodingView(operand));
    auto const depth_offset = child.depth_offset();
    for (auto& depth : operand_expr.depths_)
    {
        depth += depth_offset;
    }
    frame.value = lua::make_object(sol::nil);
    exec.Push(Interpreter::Frame(std::move(operand_expr)), &Interpreter::OnReturn);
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
    auto const is_expression = is_native_encoding(frame.value)
        || (value_type == sol::type::table
            && Encoding::has_serialized_fields(frame.value.as<sol::table>()));
    if (!is_expression)
    {
        sol::object lhs, rhs;
        if (read_binary_operands(frame.value, lhs, rhs) && lhs != sol::nil && rhs != sol::nil)
        {
            frame.value = std::move(lhs);
            exec.result() = std::move(rhs);
        }
    }
    exec.Next(&OnFlipApply);
}

} // namespace eval


} // namespace impl
} // namespace haikan
