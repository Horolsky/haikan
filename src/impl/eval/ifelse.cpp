#include <cstdint>
#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"

namespace haikan {
namespace impl {

namespace
{

enum class PayloadType : std::uint8_t
{
    PlainValue,
    Match,
    Pass,
    DecodeError,
};

sol::object get_payload(sol::object const& object, PayloadType& type)
{
    type = PayloadType::PlainValue;
    bool const native = is_native_encoding(object);
    if (!native && !object.is<sol::table>())
    {
        return object;
    }

    if (!native && !Encoding::has_serialized_fields(object.as<sol::table>()))
    {
        return object;
    }
    sol::object failure;
    Encoding const encoding(object, &failure);
    if (failure.valid())
    {
        type = PayloadType::DecodeError;
        return failure;
    }

    EncodingView const payload(encoding);
    if (payload.opcode() == Keyword::_Select)
    {
        type = PayloadType::Match;
    }
    else if (payload.opcode() == Keyword::_Forward)
    {
        type = PayloadType::Pass;
    }
    else
    {
        return object;
    }

    auto const wrapper = payload.subtree(0);
    if (wrapper.arity() != 1)
    {
        type = PayloadType::DecodeError;
        return lua::make_object(error("invalid conditional payload arity", keyword_to_str(payload.opcode())));
    }
    return wrapper.child(0).to_value();
}

sol::object make_payload(Keyword const keyword, sol::object value)
{
    Encoding child(std::move(value));
    Encoding payload(keyword);
    payload.append_to_root(EncodingView(child));
    return EncodingView(payload).to_value();
}

} // namespace

template <> sol::object Interpreter::Evaluate<Keyword::_Forward>(sol::object const&, sol::object const& rhs) const { return rhs; }
template <> sol::object Interpreter::Evaluate<Keyword::_Select>(sol::object const&, sol::object const& rhs) const { return rhs; }

namespace eval {

namespace {

void OnClauseSelection(Interpreter::StepToken, Interpreter::Execution& exec)
{
    if (exec.ResumeValue(&OnClauseSelection) == TransitionResult::Ready)
    {
        exec.result() = make_payload(Keyword::_Select, exec.result());
        exec.Next(&Interpreter::OnReturn);
    }
}

void OnClauseCondition(Interpreter::StepToken, Interpreter::Execution& exec)
{
    if (exec.ResumeValue(&OnClauseCondition) == TransitionResult::Scheduled)
    {
        return;
    }

    auto& frame = exec.frame();
    exec.Next(&Interpreter::OnReturn);
    sol::object predicate = exec.result();
    if (!predicate.is<bool>())
    {
        predicate = OperatorRegistry::get(predicate)
            .map([&](OperatorTable op) {
                return op.apply(Keyword::Bool, predicate);
            })
            .value_or_eval([] {
                return lua::make_object(error("invalid operands", "If/Elif"));
            });
    }
    if (predicate.is<error>())
    {
        exec.result() = std::move(predicate);
        return;
    }

    auto const alternative = frame.expr.child(2);
    if (predicate.as<bool>())
    {
        exec.result() = frame.value;
        exec.Push(Interpreter::Frame(frame.expr.child(1)), alternative.empty()
            ? &OnClauseSelection : &Interpreter::OnReturnChild);
    }
    else if (!alternative.empty())
    {
        exec.result() = frame.value;
        exec.Push(Interpreter::Frame(alternative), &Interpreter::OnReturnChild);
    }
    else
    {
        exec.result() = make_payload(Keyword::_Forward, frame.value);
    }
}

} // namespace

template <> void OnEvaluate<Keyword::If>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    PayloadType type;
    auto value = get_payload(exec.result(), type);
    if (type == PayloadType::DecodeError)
    {
        exec.result() = std::move(value);
        exec.Next(&Interpreter::OnReturn);
        return;
    }
    if (type != PayloadType::PlainValue)
    {
        exec.result() = lua::make_object(error("missing If", "Else"));
        exec.Next(&Interpreter::OnReturn);
        return;
    }
    frame.value = exec.result();
    exec.Push(Interpreter::Frame(frame.expr.child(0)), &OnClauseCondition);
}

template <> void OnEvaluate<Keyword::Elif>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    exec.Next(&Interpreter::OnReturn);
    PayloadType type;
    sol::object const value = get_payload(exec.result(), type);
    if (type == PayloadType::DecodeError)
    {
        exec.result() = value;
        return;
    }
    if (type == PayloadType::PlainValue)
    {
        exec.result() = lua::make_object(error("missing If", "Else"));
        return;
    }
    if (type == PayloadType::Match)
    {
        return;
    }

    exec.result() = value;
    frame.value = value;
    exec.Push(Interpreter::Frame(frame.expr.child(0)), &OnClauseCondition);
}

template <> void OnEvaluate<Keyword::Else>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    exec.Next(&Interpreter::OnReturn);
    PayloadType type;
    sol::object const value = get_payload(exec.result(), type);
    if (type == PayloadType::PlainValue)
    {
        exec.result() = lua::make_object(error("missing If", "Else"));
        return;
    }
    if (type == PayloadType::Match || type == PayloadType::DecodeError)
    {
        exec.result() = value;
        return;
    }

    exec.result() = value;
    exec.Push(Interpreter::Frame(frame.expr.child(0)), &Interpreter::OnReturnChild);
}

} // namespace eval

} // namespace impl
} // namespace haikan
