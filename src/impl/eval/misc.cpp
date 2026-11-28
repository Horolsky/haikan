#include <cstdint>
#include "haikan/null.hpp"
#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"

namespace haikan {
namespace impl {

template <> sol::object Interpreter::Evaluate<Keyword::_Literal>(sol::object const&, sol::object const& rhs) const
{
    return rhs;
}

template <> sol::object Interpreter::Evaluate<Keyword::_Void>(sol::object const&, sol::object const&) const
{
    return sol::nil;
}

template <> sol::object Interpreter::Evaluate<Keyword::D>(sol::object const&lhs, sol::object const& rhs) const
{
    return lhs.valid() && lhs != sol::nil && !lhs.is<haikan::null>() && !lhs.is<error>()
        ? lhs : rhs;
}

namespace eval {

template <> void OnEvaluate<Keyword::Id>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    exec.Next(&Interpreter::OnReturn);
}

template <> void OnEvaluate<Keyword::Q>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    auto const arity = frame.expr.arity();
    if (arity > 1)
    {
        exec.result() = frame.expr.slice(1, frame.expr.size() - 1).to_object();
    }
    else
    {
        exec.result() = frame.expr.child(0).to_object();
    }
    exec.Next(&Interpreter::OnReturn);
}

} // namespace eval

} // namespace impl
} // namespace haikan
