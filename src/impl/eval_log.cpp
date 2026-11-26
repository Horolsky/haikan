/**
 * @file
 * @copyright (c) Copyright 2022-2023 Volvo Car Corporation
 * @copyright (c) Copyright 2024-2025 Zenseact AB
 * @license SPDX-License-Identifier: Apache-2.0
 */
#include <cstdint>
#include <ostream>
#include <sstream>

#include <boost/utility/string_view.hpp>


#include "haikan/impl/eval_log.hpp"
#include "haikan/impl/expression.hpp"
#include "haikan/serialization.hpp"
#include "haikan/logger.hpp"


#define SET_BIT(x, n) ((x) |= (1UL << (n)))
#define TEST_BIT(x, n) ((x) & (1UL << (n)))
#define CLEAR_BIT(x, n) ((x) &= ~(1UL << (n)))


namespace haikan {
namespace impl {
namespace {

void write_sequence(std::ostream& os, EvalLog::Sequence const& sequence)
{
    os << '{';
    bool first = true;
    for (auto const& value : sequence.values)
    {
        if (!first) os << ',';
        Expression(value).prettify_to(os);
        first = false;
    }
    if (!sequence.complete)
    {
        if (!first) os << ',';
        os << "...";
    }
    os << '}';
}

std::string sequence_string(EvalLog::Sequence const& sequence)
{
    std::ostringstream os;
    write_sequence(os, sequence);
    return os.str();
}

void trim_line(std::ostream& os, EvalLog::Record const& rec)
{
    constexpr std::size_t BuffSize {100};
    constexpr std::size_t MinExpr = 10;

    std::size_t const depth = rec.depth;
    std::size_t const capacity = BuffSize - 4U*depth;

    if ((capacity < 3*MinExpr) || capacity > BuffSize)
    {
        os << "...\n";
        return;
    }

    char buf_f[BuffSize];
    char buf_x[BuffSize];
    char buf_fx[BuffSize];


    auto const shrink = [](boost::string_view& view, std::uint64_t const n){
        if (view.size() < n) return;
        view = view.substr(0, n);
        if (n < 3) return;
        if (n == 3) {
            view = "...";
            return;
        }
        char* buf = const_cast<char*>(view.data());
        buf[n-1] = '.';
        buf[n-2] = '.';
        buf[n-3] = '.';
        return;
    };


    Expression e_f(rec.expr);
    Expression e_x(rec.x);
    Expression e_fx(rec.result);

    e_f.prettify_to(buf_f);
    e_x.prettify_to(buf_x);
    e_fx.prettify_to(buf_fx);

    boost::string_view f = buf_f;
    auto input = rec.input_sequence ? sequence_string(*rec.input_sequence) : std::string{};
    auto result = rec.result_sequence ? sequence_string(*rec.result_sequence) : std::string{};
    boost::string_view x = rec.input_sequence ? &input[0] : buf_x;
    boost::string_view fx = rec.result_sequence ? &result[0] : buf_fx;

    std::size_t total_size = f.size() + x.size() + fx.size();

    if (total_size > capacity)
    {
        shrink(fx, capacity - 2*MinExpr);
        total_size = f.size() + x.size() + fx.size();
    }

    if (total_size > capacity)
    {
        shrink(x, MinExpr);
        total_size = f.size() + x.size() + fx.size();
    }

    if (total_size > capacity)
    {
        std::uint64_t const n =  total_size - capacity;
        shrink(f, (n < fx.size()) ? f.size() - n : MinExpr);
    }
    os << f << " $ " << x  << " = " << fx << '\n';
}

} // namespace


void EvalLog::format(std::ostream& os, std::vector<Record> const& log, int const indent)
{

    std::uint64_t prev_depth = 0;
    std::size_t vertical_groups = 0;

    auto const notrim = Logger::is_notrim_enabled();

    auto const format_record = [&](auto const& self, Record const& rec) -> void
    {
        if (rec.deferred_children)
        {
            for (auto const& child : *rec.deferred_children)
            {
                self(self, child);
            }
        }
        std::uint64_t const depth = rec.depth;

        if(!notrim && depth > 20)
        {
            return;
        }

        if (prev_depth < depth && prev_depth > 0)
        {
            SET_BIT(vertical_groups, prev_depth);
        }

        os << std::string(indent, ' ');

        for (std::uint64_t i = 0; i < depth; ++i)
        {
            os << (TEST_BIT(vertical_groups, i) ? "│   " : "   ");
        }

        if (depth == 0)
        {
            os << "□  "; // QED
        }
        else if (prev_depth == depth || TEST_BIT(vertical_groups, depth))
        {
            os << "├── ";
        }
        else
        {
            os << "┌── ";
        }

        if (TEST_BIT(vertical_groups, depth))
        {
            CLEAR_BIT(vertical_groups, depth);
        }

        if (notrim)
        {
            // Expression f(rec.expr);
            // Expression x(rec.x);
            // Expression fx(rec.result);

            if (rec.input_sequence)
            {
                write_sequence(os, *rec.input_sequence);
                os << " | ";
            }
            else if (rec.x.valid())
            {
                // lua_to_stream(os,  to_plain_lua(rec.x), 0, false);
                Expression(rec.x).prettify_to(os);
                os << " | ";
            }
            rec.expr.prettify_to(os);
            // x.prettify_to(os);
            os << " = ";


            // lua_to_stream(os, to_plain_lua(rec.result), 0, false);
            if (rec.result_sequence)
            {
                write_sequence(os, *rec.result_sequence);
            }
            else
            {
                Expression(rec.result).prettify_to(os);
            }
            // fx.prettify_to(os);
            os << '\n';
        }
        else
        {
            trim_line(os, rec);
        }

        prev_depth = depth;
    };
    for (auto const& rec : log)
    {
        format_record(format_record, rec);
    }
}


std::string EvalLog::str(int const indent) const
{
    if (stack)
    {
        std::stringstream ss;
        EvalLog::format(ss, *stack, indent);
        return ss.str();
    }
    return "";
}

std::ostream& operator<<(std::ostream& os, EvalLog const& log)
{
    if (log.stack)
    {
        EvalLog::format(os, *log.stack, 0);
    }
    return os;
}


void EvalLog::push(Expression const& expr, sol::object const& x, sol::object const& result, std::uint64_t const depth) const
{
    if (!stack)
    {
        return;
    }
    stack->push_back({expr, x, result, depth});
}


EvalLog EvalLog::make()
{
    return {std::make_shared<std::vector<Record>>()};
}


}  // namespace impl
}  // namespace haikan
