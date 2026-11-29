/**
 * @file
 * @copyright (c) Copyright 2026 Oleksandr Khorolskyi
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include "haikan/impl/generic_operand.hpp"
#include "haikan/impl/encoding.hpp"
#include "haikan/impl/operators.hpp"
#include "haikan/null.hpp"

#include <cmath>


namespace haikan {
namespace impl {

namespace
{

template <class F>
GenericOperand evaluate_nil(F, GenericOperand const& lhs, GenericOperand const&)
{
    return sol::make_object(lhs.lua_state(), error("invalid operands", type_name<F>()));
};

GenericOperand evaluate_nil(op::equal_to, GenericOperand const& lhs, GenericOperand const& rhs)
{
    return sol::make_object(lhs.lua_state(), lhs.is<sol::nil_t>() && rhs.is<sol::nil_t>());
};

GenericOperand evaluate_nil(op::not_equal_to, GenericOperand const& lhs, GenericOperand const& rhs)
{
    return sol::make_object(lhs.lua_state(), !(lhs.is<sol::nil_t>() && rhs.is<sol::nil_t>()));
};

template <class F>
GenericOperand evaluate_heterogeneous(F, GenericOperand const& lhs, char const* where)
{
    return sol::make_object(lhs.lua_state(), error("invalid operands", where));
}

GenericOperand evaluate_heterogeneous(op::equal_to, GenericOperand const& lhs, char const*)
{
    return sol::make_object(lhs.lua_state(), false);
}

GenericOperand evaluate_heterogeneous(op::not_equal_to, GenericOperand const& lhs, char const*)
{
    return sol::make_object(lhs.lua_state(), true);
}

template <class F>
GenericOperand evaluate(F&& f, GenericOperand const& lhs, GenericOperand const& rhs)
{
    if (HAIKAN_UNLIKELY((!lhs.valid() || !rhs.valid())))
    {
        return evaluate_nil(f, lhs, rhs);
    }

    sol::object result;

    if (HAIKAN_UNLIKELY(lhs.get_type() != rhs.get_type()))
    {
        return evaluate_heterogeneous(f, lhs, BOOST_CURRENT_FUNCTION);
    }

    switch (lhs.get_type())
    {
    case sol::type::nil:   result = f(lhs.lua_state(), sol::nil, sol::nil); break;
    case sol::type::number:
    {
        lua_State* const L = lhs.lua_state();
        lhs.push();
        rhs.push();
        using operation_type = typename std::decay<F>::type;
        constexpr bool promote_integers =
            !std::is_same<operation_type, op::divide>::value &&
            !std::is_same<operation_type, op::modulo>::value;
        if (promote_integers && lua_isinteger(L, -2) && lua_isinteger(L, -1))
        {
            lua_Integer const lhs_value = lua_tointeger(L, -2);
            lua_Integer const rhs_value = lua_tointeger(L, -1);
            lua_pop(L, 2);
            result = f(L, lhs_value, rhs_value);
        }
        else
        {
            lua_Number const lhs_value = lua_tonumber(L, -2);
            lua_Number const rhs_value = lua_tonumber(L, -1);
            lua_pop(L, 2);
            result = f(L, lhs_value, rhs_value);
        }
        break;
    }
    case sol::type::string: result = f(lhs.lua_state(), lhs.as<std::string>(), rhs.as<std::string>()); break;
    case sol::type::boolean: result = f(lhs.lua_state(), lhs.as<bool>(), rhs.as<bool>()); break;
    case sol::type::userdata:
    {
        bool const lhs_null = lhs.is<haikan::null>();
        bool const rhs_null = rhs.is<haikan::null>();
        if (lhs_null && rhs_null)
        {
            return f(lhs.lua_state(), haikan::null{}, haikan::null{});
        }
        if (lhs_null || rhs_null)
        {
            return evaluate_heterogeneous(f, lhs, BOOST_CURRENT_FUNCTION);
        }
        bool const lhs_encoding = is_native_encoding(lhs);
        bool const rhs_encoding = is_native_encoding(rhs);
        if (lhs_encoding && rhs_encoding)
        {
            return f(lhs.lua_state(), lhs.as<Encoding>(), rhs.as<Encoding>());
        }
        if (lhs_encoding || rhs_encoding)
        {
            return evaluate_heterogeneous(f, lhs, BOOST_CURRENT_FUNCTION);
        }
        return sol::make_object(lhs.lua_state(), error("invalid operands", BOOST_CURRENT_FUNCTION));
    }
    case sol::type::table: result = f(lhs.lua_state(), lhs.as<sol::table>(), rhs.as<sol::table>());

    default:
        result = sol::make_object(lhs.lua_state(), error("invalid operands", BOOST_CURRENT_FUNCTION)); break;
    }
    return GenericOperand{result};
}

template <class F>
GenericOperand evaluate(F&& f, GenericOperand const& arg)
{
    switch (arg.get_type())
    {
    case sol::type::number:
    {
        lua_State* const L = arg.lua_state();
        arg.push();
        if (lua_isinteger(L, -1))
        {
            lua_Integer const value = lua_tointeger(L, -1);
            lua_pop(L, 1);
            return f(L, value);
        }
        lua_Number const value = lua_tonumber(L, -1);
        lua_pop(L, 1);
        return f(L, value);
    }
    case sol::type::string: return f(arg.lua_state(), arg.as<std::string>());
    case sol::type::boolean: return f(arg.lua_state(), arg.as<bool>());
    case sol::type::table: return f(arg.lua_state(), arg.as<sol::table>());

    default:
        return sol::make_object(arg.lua_state(), error("invalid operands", BOOST_CURRENT_FUNCTION));
    }
}
} // namespace


GenericOperand::operator bool() const
{
    switch (get_type())
    {
    case sol::type::none:
    case sol::type::nil: return false;
    case sol::type::boolean: return as<bool>();
    case sol::type::number: return as<lua_Number>() != 0;
    case sol::type::string: return !as<std::string>().empty();
    case sol::type::table: return as<sol::table>().size() != 0;
    case sol::type::userdata:
    {
        lua_State* const L = lua_state();
        int const top = lua_gettop(L);
        lua_pushcfunction(L, [](lua_State* state) -> int {
            lua_len(state, 1);
            return 1;
        });
        push();
        int const status = lua_pcall(L, 1, 1, 0);
        bool const has_length = status == LUA_OK && lua_isnumber(L, -1);
        bool const result = !has_length || lua_tointeger(L, -1) != 0;
        lua_settop(L, top);
        return result;
    }
    default: return true;
    }
}


GenericOperand operator+(GenericOperand const& lhs, GenericOperand const& rhs)  { return evaluate(op::plus()         , lhs, rhs); }
GenericOperand operator-(GenericOperand const& lhs, GenericOperand const& rhs)  { return evaluate(op::minus()        , lhs, rhs); }
GenericOperand operator*(GenericOperand const& lhs, GenericOperand const& rhs)  { return evaluate(op::multiply()    , lhs, rhs); }
GenericOperand operator/(GenericOperand const& lhs, GenericOperand const& rhs)  { return evaluate(op::divide()       , lhs, rhs); }
GenericOperand operator%(GenericOperand const& lhs, GenericOperand const& rhs)  { return evaluate(op::modulo()       , lhs, rhs); }
GenericOperand operator==(GenericOperand const& lhs, GenericOperand const& rhs) { return evaluate(op::equal_to()     , lhs, rhs); }
GenericOperand operator!=(GenericOperand const& lhs, GenericOperand const& rhs) { return evaluate(op::not_equal_to() , lhs, rhs); }
GenericOperand operator<(GenericOperand const& lhs, GenericOperand const& rhs)  { return evaluate(op::less()         , lhs, rhs); }
GenericOperand operator>(GenericOperand const& lhs, GenericOperand const& rhs)  { return evaluate(op::greater()      , lhs, rhs); }
GenericOperand operator<=(GenericOperand const& lhs, GenericOperand const& rhs) { return evaluate(op::less_equal()   , lhs, rhs); }
GenericOperand operator>=(GenericOperand const& lhs, GenericOperand const& rhs) { return evaluate(op::greater_equal(), lhs, rhs); }
GenericOperand operator&&(GenericOperand const& lhs, GenericOperand const& rhs) { return evaluate(op::logical_and()  , lhs, rhs); }
GenericOperand operator||(GenericOperand const& lhs, GenericOperand const& rhs) { return evaluate(op::logical_or()   , lhs, rhs); }
GenericOperand operator&(GenericOperand const& lhs, GenericOperand const& rhs)  { return evaluate(op::bit_and()      , lhs, rhs); }
GenericOperand operator|(GenericOperand const& lhs, GenericOperand const& rhs)  { return evaluate(op::bit_or()       , lhs, rhs); }
GenericOperand operator^(GenericOperand const& lhs, GenericOperand const& rhs)  { return evaluate(op::bit_xor()      , lhs, rhs); }
GenericOperand operator<<(GenericOperand const& lhs, GenericOperand const& rhs) { return evaluate(op::left_shift()   , lhs, rhs); }
GenericOperand operator>>(GenericOperand const& lhs, GenericOperand const& rhs) { return evaluate(op::right_shift()  , lhs, rhs); }

GenericOperand operator~(GenericOperand const& arg) { return evaluate(op::complement(), arg); }
GenericOperand operator!(GenericOperand const& arg) { return evaluate(op::logical_not(), arg); }
GenericOperand operator-(GenericOperand const& arg) { return evaluate(op::negate(), arg); }



} // namespace impl
} // namespace haikan
