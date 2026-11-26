/**
 * @file
 * @license SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <ostream>

#include <boost/describe.hpp>

namespace haikan {

/// A data value represented as userdata in Lua, distinct from Lua nil.
struct null {};

BOOST_DESCRIBE_STRUCT(null, (), ());

constexpr bool operator==(null, null) noexcept { return true; }
constexpr bool operator!=(null, null) noexcept { return false; }

inline std::ostream& operator<<(std::ostream& os, null)
{
    return os << "null";
}

} // namespace haikan
