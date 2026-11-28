#include <cstdint>
#include <boost/utility/string_view.hpp>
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
};

sol::object get_payload(sol::object const& object, PayloadType& type)
{
    type = PayloadType::PlainValue;
    if (!object.is<sol::table>())
    {
        return object;
    }

    sol::table const table = object.as<sol::table>();
    sol::object const keywords_object = table["keywords"];
    if (!keywords_object.is<sol::table>())
    {
        return object;
    }

    sol::object const opcode_object = keywords_object.as<sol::table>()[1];
    if (opcode_object.get_type() != sol::type::string)
    {
        return object;
    }

    boost::string_view const opcode = opcode_object.as<char const*>();
    if (opcode == "_Select")
    {
        type = PayloadType::Match;
    }
    else if (opcode == "_Forward")
    {
        type = PayloadType::Pass;
    }
    else
    {
        return object;
    }

    Encoding const encoding(object);
    EncodingView const payload(encoding);
    return payload.child(0).to_object();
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
        exec.result() = Encoding(Keyword::_Select, {Encoding(exec.result())}).to_object();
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
        exec.result() = Encoding(Keyword::_Forward, {Encoding(frame.value)}).to_object();
    }
}

} // namespace

template <> void OnEvaluate<Keyword::If>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    PayloadType type;
    std::ignore = get_payload(exec.result(), type);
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
    if (type == PayloadType::Match)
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
