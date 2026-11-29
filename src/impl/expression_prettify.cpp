/**
 * \file
 * \copyright (c) Copyright 2024-2025 Zenseact AB
 * \license SPDX-License-Identifier: Apache-2.0
 */

#include "haikan/impl/expression.hpp"
#include "haikan/impl/keyword_grammar.hpp"

namespace haikan {
namespace impl {

boost::json::string_view Expression::keyword_to_str() const
{
    return ::haikan::impl::keyword_to_str(keyword());
}

std::string Expression::prettify() const
{
    return encoding_view().prettify();
}

std::ostream& Expression::prettify_to(std::ostream& os) const
{
    return encoding_view().prettify_to(os);
}


void Expression::prettify_to(char* buff, std::size_t n) const
{
    encoding_view().prettify_to(buff, n);
}

std::ostream& operator<<(std::ostream& os, Expression const& expr)
{
    return expr.prettify_to(os);
}

// haikan::Logger& operator<<(haikan::Logger& logger, Expression const& expr)
// {
//     logger << static_cast<boost::json::value>(expr.prettify());
//     return logger;
// }

// Boost JSON conversion from Expression
// void tag_invoke(boost::json::value_from_tag const&, boost::json::value& v, Expression const& ev)
// {
//     v = ev.to_json();
// }

} // namespace impl
} // namespace haikan
