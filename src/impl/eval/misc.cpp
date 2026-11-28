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
    auto const expression = exec.frame().expr;
    auto const payload = expression.arity() > 1
        ? expression.slice(1, expression.size() - 1)
        : expression.child(0);
    exec.result() = payload.to_object();
    exec.Next(&Interpreter::OnReturn);
}

} // namespace eval

} // namespace impl
} // namespace haikan
