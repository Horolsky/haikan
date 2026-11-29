/**
 * @file
 * @copyright (c) Copyright 2026 Oleksandr Khorolskyi
 * @license SPDX-License-Identifier: Apache-2.0
 */

extern "C"
{
#include <lua.h>
}

#include "haikan/impl/lua_numbers.hpp"
#include "haikan/impl/lua_state.hpp"


namespace haikan {
namespace impl {
namespace {

template <class T>
std::complex<double> to_complex_impl(std::complex<T> const& num)
{
    return {static_cast<double>(num.real()), static_cast<double>(num.imag())};
}

template <class T>
sol::object from_complex(std::complex<T> num)
{
    return num.imag()
        ? lua::make_object(num)
        : lua::make_object(num.real());
}


} // namespace


std::complex<double> to_complex(sol::object const& obj)
{
    if (obj.is<std::complex<double>>())
    {
        return obj.as<std::complex<double>>();
    }
    if (obj.is<std::complex<float>>())
    {
        return to_complex_impl(obj.as<std::complex<float>>());
    }
    if (obj.is<std::complex<int>>())
    {
        return to_complex_impl(obj.as<std::complex<int>>());
    }
    return {obj.as<double>()};
}


sol::object eval_complex(complex_fn f, sol::object const& lhs, sol::object const& rhs)
{
    (void)rhs;
    return from_complex(f(to_complex(lhs)));
}

sol::object eval_real(real_fn f, sol::object const& lhs, sol::object const& rhs)
{
    (void)rhs;
    return lua::make_object(f(lhs.as<double>()));
}

sol::object eval_complex_to_real(complex_to_real_fn f, sol::object const& lhs, sol::object const& rhs)
{
    (void)rhs;
    return lua::make_object(f(to_complex(lhs)));
}

} // namespace impl
} // namespace haikan
