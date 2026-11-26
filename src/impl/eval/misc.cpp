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

template <> void Interpreter::Evaluate<Keyword::Id>(Interpreter::Stack& stack)
{
    stack.front().continuation = &Interpreter::OnReturn;
}

template <> void Interpreter::Evaluate<Keyword::Q>(Interpreter::Stack& stack)
{
    auto& frame = stack.front();
    auto const arity = frame.expr.arity();
    if (arity > 1)
    {
        register_ = frame.expr.slice(1, frame.expr.size() - 1).to_object();
    }
    else
    {
        register_ = frame.expr.child(0).to_object();
    }
    frame.continuation = &Interpreter::OnReturn;
}

} // namespace impl
} // namespace haikan
