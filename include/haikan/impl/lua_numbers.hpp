/**
 * @file
 * @copyright (c) Copyright 2026 Oleksandr Khorolskyi
 * @license SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <complex>
#include <ostream>


#include <boost/optional.hpp>

#define SOL_ALL_SAFETIES_ON
#define SOL_CHECK_ARGUMENTS
#include <sol/sol.hpp>

namespace haikan {
namespace impl {

typedef std::complex<double> (*complex_fn)(std::complex<double> const&);
typedef double (*real_fn)(double);
typedef double (*complex_to_real_fn)(std::complex<double> const&);

std::complex<double> to_complex(sol::object const& obj);

sol::object eval_complex(complex_fn f, sol::object const& lhs, sol::object const& rhs);

sol::object eval_real(real_fn f, sol::object const& lhs, sol::object const& rhs);

sol::object eval_complex_to_real(complex_to_real_fn f, sol::object const& lhs, sol::object const& rhs);

} // namespace impl
} // namespace haikan
