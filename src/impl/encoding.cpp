/**
 * @file
 * @copyright (c) Copyright 2022-2023 Volvo Car Corporation
 * @copyright (c) Copyright 2024-2025 Zenseact AB
 * @copyright (c) Copyright 2026 Oleksandr Khorolskyi
 * @license SPDX-License-Identifier: Apache-2.0
 */
#include <algorithm>
#include <iterator>
#include <list>
#include <ostream>
#include <stdexcept>
#include <utility>
#include <vector>

#include <boost/iostreams/device/array.hpp>
#include <boost/iostreams/stream.hpp>
#include <boost/optional.hpp>
#include <boost/utility/string_view.hpp>

#include "haikan/serialization.hpp"
#include "haikan/error.hpp"
#include "haikan/reflection_meta.hpp"
#include "haikan/impl/encoding.hpp"
#include "haikan/impl/expression_grammar.hpp"
#include "haikan/impl/keyword.hpp"
#include "haikan/impl/keyword_attributes.hpp"
#include "haikan/impl/keyword_tag_invoke.hpp"
#include "haikan/impl/keyword_grammar.hpp"
#include "haikan/impl/lua_json_conversion.hpp"
#include "haikan/logger.hpp"
#include "haikan/impl/lua_state.hpp"
#include "haikan/impl/pp.hpp"


namespace haikan {
namespace impl {

constexpr lua_Integer Encoding::serialization_version;

bool is_native_encoding(lua_State* const state, int const index) noexcept
{
    if (state == nullptr || lua_type(state, index) != LUA_TUSERDATA)
    {
        return false;
    }
    if (lua_getmetatable(state, index) == 0)
    {
        return false;
    }
    lua_pushliteral(state, "__haikan_encoding");
    lua_rawget(state, -2);
    bool const result = lua_toboolean(state, -1) != 0;
    lua_pop(state, 2);
    return result;
}

bool is_native_encoding(sol::object const& value) noexcept
{
    if (!value.valid() || value.lua_state() == nullptr
        || value.get_type() != sol::type::userdata)
    {
        return false;
    }
    value.push();
    bool const result = is_native_encoding(value.lua_state(), -1);
    lua_pop(value.lua_state(), 1);
    return result;
}

namespace {

boost::optional<lua_Integer> read_integer(sol::object const& value)
{
    if (value.get_type() != sol::type::number)
    {
        return boost::none;
    }
    auto* const state = value.lua_state();
    value.push();
    int valid = 0;
    auto const integer = lua_tointegerx(state, -1, &valid);
    lua_pop(state, 1);
    return valid ? boost::optional<lua_Integer>(integer) : boost::none;
}

bool object_equal(sol::object const& lhs, sol::object const& rhs)
{
    if (HAIKAN_UNLIKELY(!lhs.valid()))
    {
        return !rhs.valid() || (rhs.lua_state() != nullptr && rhs == sol::nil);
    }
    if (HAIKAN_UNLIKELY(!rhs.valid()))
    {
        return lhs.lua_state() != nullptr && lhs == sol::nil;
    }
    if (HAIKAN_UNLIKELY(lhs.lua_state() == nullptr || rhs.lua_state() == nullptr))
    {
        return lhs.lua_state() == rhs.lua_state();
    }
    if (HAIKAN_UNLIKELY(is_native_encoding(lhs) && is_native_encoding(rhs)))
    {
        return lhs.as<Encoding>() == rhs.as<Encoding>();
    }
    return lhs == rhs;
}

// Lua omits nil entries. Data and type metadata are sparse, but any
// populated slot must belong to the AST.
bool valid_vector_keys(sol::table const& table, std::size_t const count)
{
    for (auto const& item : table)
    {
        auto const index = read_integer(item.first);
        if (!index || *index < 1 || static_cast<std::size_t>(*index) > count)
        {
            return false;
        }
    }
    return true;
}

boost::optional<Encoding> decode_expression(sol::table const& fields)
{
    auto const version = read_integer(lua::raw_lookup(fields, "haikan"));
    auto const keywords_field = lua::raw_lookup(fields, "keywords");
    auto const depths_field = lua::raw_lookup(fields, "depths");
    auto const data_field = lua::raw_lookup(fields, "data");
    auto const types_field = lua::raw_lookup(fields, "types");
    if (!version || *version != Encoding::serialization_version
        || keywords_field.get_type() != sol::type::table
        || depths_field.get_type() != sol::type::table
        || data_field.get_type() != sol::type::table
        || (types_field != sol::nil && types_field.get_type() != sol::type::table))
    {
        return boost::none;
    }

    auto const keywords = keywords_field.as<sol::table>();
    auto const depths = depths_field.as<sol::table>();
    auto const data = data_field.as<sol::table>();
    auto const types = types_field.as<sol::optional<sol::table>>();
    keywords.push();
    auto const count = lua_rawlen(fields.lua_state(), -1);
    lua_pop(fields.lua_state(), 1);
    if (!valid_vector_keys(keywords, count) || !valid_vector_keys(depths, count)
        || !valid_vector_keys(data, count) || (types && !valid_vector_keys(*types, count)))
    {
        return boost::none;
    }

    Encoding decoded;
    decoded.keywords_.reserve(count);
    decoded.depths_.reserve(count);
    decoded.data_.reserve(count);
    static KeywordSymbol const keyword{};
    std::size_t previous_depth = 0;
    for (std::size_t i = 1; i <= count; ++i)
    {
        auto const name = lua::raw_lookup(keywords, i);
        auto const level = read_integer(lua::raw_lookup(depths, i));
        if (name.get_type() != sol::type::string || !level)
        {
            return boost::none;
        }
        auto const text = name.as<std::string>();
        auto start = text.data();
        auto const end = start + text.size();
        Keyword opcode = Keyword::Undefined;
        if (!boost::spirit::qi::parse(start, end, keyword, opcode) || start != end
            || opcode == Keyword::Undefined || opcode >= Keyword::_count)
        {
            return boost::none;
        }
        if (*level < 0 || (i == 1 && *level != 0)
            || static_cast<std::size_t>(*level) > previous_depth + 1)
        {
            return boost::none;
        }
        // Quotes with multiple operands encode a forest, so later roots at depth zero are valid.
        previous_depth = static_cast<std::size_t>(*level);
        decoded.push_back(opcode, previous_depth, lua::raw_lookup(data, i));
    }

    if (types)
    {
        for (auto const& item : *types)
        {
            if (!read_integer(item.second))
            {
                return boost::none;
            }
        }
        for (auto const& item : *types)
        {
            auto const meta = get_rmeta(fields.lua_state(), static_cast<std::size_t>(item.second.as<lua_Integer>()));
            if (meta && meta->deserialize)
            {
                auto& slot = decoded.data_[item.first.as<std::size_t>() - 1];
                try
                {
                    auto restored = meta->deserialize(slot);
                    if (restored != sol::nil)
                    {
                        slot = std::move(restored);
                    }
                }
                catch (std::exception const&)
                {
                    return boost::none;
                }
            }
        }
    }
    return decoded;
}

} // namespace

Encoding::Encoding(Keyword const& keyword)
{
    push_back(keyword, 0, sol::nil);
}

bool Encoding::has_serialized_fields(sol::table const& table)
{
    return lua::raw_lookup(table, "haikan") != sol::nil;
}

Encoding::Encoding(sol::object value, sol::object* const decode_error)
{

    if (is_native_encoding(value))
    {
        Encoding const& native = value.as<Encoding const&>();
        keywords_ = native.keywords_;
        depths_ = native.depths_;
        data_ = native.data_;
        return;
    }

    if (value.get_type() == sol::type::table)
    {
        auto const as_table = value.as<sol::table>();
        if (has_serialized_fields(as_table))
        {
            if (auto decoded = decode_expression(as_table))
            {
                *this = std::move(*decoded);
            }
            else
            {
                auto failure = lua::make_object(error("malformed serialized expression", "Encoding"));
                push_back(Keyword::_Literal, 0, failure);
                if (decode_error)
                {
                    *decode_error = std::move(failure);
                }
            }
            return;
        }
    }

    auto k = Keyword::_Literal;
    if (value.get_type() == sol::type::string)
    {
        boost::string_view str = value.as<char const*>();
        if (is_preproc_token(str))
        {
            k = Keyword::PreProc;
        }
        else if (is_link_token(str))
        {
            k = Keyword::Link;
        }
    }
    else if(value.is<error>())
    {
        k = Keyword::Err;
    }
    push_back(k, 0, value);
}





Encoding::Encoding(Keyword const& keyword, std::move_iterator<Encoding const*> begin, std::move_iterator<Encoding const*> const end)
    : Encoding(keyword)
{
    auto total_size = size();
    for (auto it = begin; it != end; ++it)
    {
        total_size += (*it).size();
    }
    keywords_.reserve(total_size);
    depths_.reserve(total_size);
    data_.reserve(total_size);

    while(begin != end)
    {
        append_to_root(std::move((*begin++)));
    }
}

std::size_t Encoding::size() const
{
    return keywords_.size();
}

bool Encoding::operator==(Encoding const& o) const
{
    return (keywords_ == o.keywords_)
    && (depths_ == o.depths_)
    && std::equal(data_.begin(), data_.end(), o.data_.begin(), object_equal);
}

bool Encoding::operator!=(Encoding const& o) const
{
    return not operator==(o);
}


void Encoding::push_back(Keyword const& k, std::size_t const d, sol::object v)
{
    keywords_.push_back(k);
    depths_.push_back(d);
    data_.push_back(v);
}


void Encoding::append_to_root(Encoding tail)
{
    auto const offset = size();
    auto const tail_size = tail.size();
    if (tail_size == 0)
    {
        return;
    }

    keywords_.reserve(offset + tail_size);
    keywords_.insert(keywords_.end(),
        std::make_move_iterator(tail.keywords_.begin()),
        std::make_move_iterator(tail.keywords_.end()));

    data_.reserve(offset + tail_size);
    data_.insert(data_.end(),
        std::make_move_iterator(tail.data_.begin()),
        std::make_move_iterator(tail.data_.end()));

    depths_.resize(offset + tail_size);
    std::transform(tail.depths_.begin(), tail.depths_.end(), depths_.begin() + offset,
        [](std::size_t const value) { return value + 1; });
}

void Encoding::append_to_root(EncodingView const tail)
{
    auto const offset = size();
    auto const tail_size = tail.size();
    if (tail_size == 0)
    {
        return;
    }

    keywords_.reserve(offset + tail_size);
    depths_.reserve(offset + tail_size);
    data_.reserve(offset + tail_size);
    for (auto const row : tail)
    {
        keywords_.push_back(row.keyword);
        depths_.push_back(row.depth + 1);
        data_.push_back(*row.data);
    }
}



/// Single-pass preprocessing, return true if no multipass tokens left
bool Encoding::preprocess()
{
    bool complete{true};

    if (std::none_of(keywords_.begin(), keywords_.end(), [](Keyword k) { return k == Keyword::PreProc; }))
    {
        return true;
    }

    std::vector<Keyword> new_keywords;
    std::vector<std::size_t> new_depth;
    std::vector<sol::object> new_data;

    new_keywords.reserve(keywords_.size());
    new_depth.reserve(depths_.size());
    new_data.reserve(data_.size());

    for (std::size_t i = 0; i < keywords_.size(); ++i)
    {
        auto const kw = keywords_[i];
        auto const d = depths_[i];
        auto payload = data_[i];

        if (kw == Keyword::PreProc)
        {
            if (is_preproc_token(payload))
            {
                complete = false;
                new_keywords.push_back(kw);
                new_depth.push_back(d);
                new_data.push_back(payload);
                continue;
            }

            auto subenc = Encoding(payload);
            for (auto& sub_depth : subenc.depths_)
            {
                sub_depth += d;
            }

            new_keywords.insert(
                new_keywords.end(),
                std::make_move_iterator(subenc.keywords_.begin()),
                std::make_move_iterator(subenc.keywords_.end()));
            new_depth.insert(
                new_depth.end(),
                std::make_move_iterator(subenc.depths_.begin()),
                std::make_move_iterator(subenc.depths_.end()));
            new_data.insert(
                new_data.end(),
                std::make_move_iterator(subenc.data_.begin()),
                std::make_move_iterator(subenc.data_.end()));
        }
        else
        {
            new_keywords.push_back(kw);
            new_depth.push_back(d);
            new_data.push_back(payload);
        }
    }

    keywords_ = std::move(new_keywords);
    depths_ = std::move(new_depth);
    data_ = std::move(new_data);

    return complete;
}


sol::object Encoding::to_object() const
{
    sol::state_view state = lua::global_state();
    for (auto const& value : data_)
    {
        if (value.valid() && value.lua_state() != nullptr)
        {
            state = sol::state_view(value.lua_state());
            break;
        }
    }

    auto keywords_out = state.create_table(static_cast<int>(size()), 0);
    auto depths_out = state.create_table(static_cast<int>(size()), 0);
    auto data_out = state.create_table(static_cast<int>(size()), 0);
    auto types_out = state.create_table(static_cast<int>(size()), 0);

    for (std::size_t i = 0; i < size(); ++i)
    {
        auto const lua_index = i + 1;
        keywords_out.set(lua_index, keyword_to_str(keywords_[i]));
        depths_out.set(lua_index, depths_[i]);

        auto const& value = data_[i];
        if (value.valid() && value.get_type() == sol::type::userdata)
        {
            sol::userdata const userdata = value.as<sol::userdata>();
            sol::object const metadata = userdata["meta"];
            if (metadata.is<ReflectionMeta>())
            {
                ReflectionMeta const& meta = metadata.as<ReflectionMeta const&>();
                if (meta.serialize)
                {
                    sol::object serialized = meta.serialize(value);
                    if (serialized != sol::nil)
                    {
                        data_out.set(lua_index, std::move(serialized));
                        types_out.set(lua_index, meta.type_index_hash);
                        continue;
                    }
                }
            }
        }
        data_out.set(lua_index, value);
    }

    return state.create_table_with(
        "haikan", serialization_version,
        "keywords", std::move(keywords_out),
        "depths", std::move(depths_out),
        "data", std::move(data_out),
        "types", std::move(types_out)
    );
}


EncodingView::EncodingView(Keyword const* keywords, std::size_t const* depths,
                           sol::object const* data, std::size_t size,
                           std::size_t index_offset) noexcept
    : keywords_(size ? keywords : nullptr)
    , depths_(size ? depths : nullptr)
    , data_(size ? data : nullptr)
    , size_(size)
    , index_offset_(size ? index_offset : 0)
{
}

EncodingView::EncodingView(Encoding const& encoding) noexcept
    : EncodingView(encoding.keywords_.data(), encoding.depths_.data(),
                   encoding.data_.data(), encoding.size(), 0)
{
}

EncodingView::ExprRow EncodingView::front() const { return at(0); }
EncodingView::ExprRow EncodingView::back() const { return at(size_ - 1); }

EncodingView::ExprRow EncodingView::at(std::size_t i) const
{
    if (i >= size_)
    {
        boost::throw_exception(std::range_error("Out of bounds EncodingView::at"));
    }
    return {keywords_[i], depths_[i] - depths_[0], &data_[i], i + index_offset_};
}

bool EncodingView::operator==(EncodingView const& o) const
{
    if (size_ != o.size_) return false;
    if (size_ == 0) return true;
    if (keywords_ == o.keywords_ && depths_ == o.depths_ && data_ == o.data_) return true;
    if (!std::equal(keywords_, keywords_ + size_, o.keywords_)) return false;

    auto const lhs_base = depths_[0];
    auto const rhs_base = o.depths_[0];
    for (std::size_t i = 0; i < size_; ++i)
    {
        if (depths_[i] - lhs_base != o.depths_[i] - rhs_base) return false;
    }
    return std::equal(data_, data_ + size_, o.data_, object_equal);
}

Encoding EncodingView::freeze() const
{
    Encoding out;
    if (empty()) return out;
    out.keywords_.assign(keywords_, keywords_ + size_);
    out.depths_.reserve(size_);
    auto const base = depths_[0];
    for (std::size_t i = 0; i < size_; ++i) out.depths_.push_back(depths_[i] - base);
    out.data_.assign(data_, data_ + size_);
    return out;
}

sol::object EncodingView::to_object() const
{

    if (size() == 0)
    {
        return lua::make_object(sol::nil);
    }

    switch (opcode())
    {
    case Keyword::_Literal:
    case Keyword::PreProc:
    case Keyword::Link:
    {
        // TODO: handle transfer error
        return to_plain_lua(data_[0]);
    }
    default:
        break;
    }

    auto keywords_out = lua::create_table(static_cast<int>(size_), 0);
    auto depth_out = lua::create_table(static_cast<int>(size_), 0);
    auto data_out = lua::create_table(static_cast<int>(size_), 0);

    auto const depth_base = depths_[0];
    for (std::size_t i = 0; i < size_; ++i)
    {
        auto const lua_index = i + 1;

        keywords_out.set(lua_index, lua::make_object(keyword_to_str(keywords_[i])));
        depth_out.set(lua_index, depths_[i] - depth_base);

        auto const& value = data_[i];
        if (value.valid() && value.get_type() == sol::type::userdata)
        {
            sol::userdata userdata = value.as<sol::userdata>();
            sol::object metadata = userdata["meta"];
            if (metadata.is<ReflectionMeta>())
            {
                ReflectionMeta const& meta = metadata.as<ReflectionMeta const&>();
                if (meta.serialize)
                {
                    sol::object result = meta.serialize(value);
                    if (result != sol::nil)
                    {
                        data_out.set(lua_index, std::move(result));
                        continue;
                    }
                }
            }
        }
        data_out.set(lua_index, value);
    }

    return lua::global_state().create_table_with(
        "haikan", Encoding::serialization_version,
        "keywords", keywords_out,
        "depths", depth_out,
        "data", data_out
    );
}

sol::object EncodingView::to_value() const
{
    if (empty())
    {
        return lua::make_object(sol::nil);
    }

    switch (opcode())
    {
    case Keyword::_Literal:
    case Keyword::PreProc:
    case Keyword::Link:
        return data_[0];
    default:
        break;
    }

    sol::state_view state = lua::global_state();
    for (std::size_t i = 0; i < size_; ++i)
    {
        if (data_[i].valid() && data_[i].lua_state() != nullptr)
        {
            state = sol::state_view(data_[i].lua_state());
            break;
        }
    }
    auto result = sol::make_object(state, freeze());
    result.push();
    if (lua_getmetatable(state.lua_state(), -1) != 0)
    {
        lua_pushliteral(state.lua_state(), "__haikan_encoding");
        lua_pushboolean(state.lua_state(), 1);
        lua_rawset(state.lua_state(), -3);
        lua_pop(state.lua_state(), 1);
    }
    lua_pop(state.lua_state(), 1);
    return result;
}

boost::json::value EncodingView::to_json() const
{
    auto const value = to_object();
    auto converted = lua_to_json(value);
    if (!converted)
    {
        throw std::runtime_error("expression value cannot be serialized as JSON");
    }
    return std::move(*converted);
}

EncodingView EncodingView::slice(std::size_t start, std::size_t count) const noexcept
{
    if (count == 0 || start > size_ || count > size_ - start) return {};
    return {keywords_ + start, depths_ + start, data_ + start, count, index_offset_ + start};
}

EncodingView EncodingView::subtree(std::size_t const node) const noexcept
{
    std::size_t ignored{};
    return traverse_siblings(node, ignored);
}

std::size_t EncodingView::arity() const noexcept
{
    if (empty()) return 0;
    return std::count(depths_, depths_ + size_, depths_[0] + 1);
}


std::vector<EncodingView> EncodingView::children() const
{
    std::vector<EncodingView> st;
    if (size() < 2)
    {
        return st;
    }
    st.reserve(size() - 1);
    std::size_t next{1};
    while(next < size())
    {
        st.emplace_back(traverse_siblings(next, next));
    }
    return st;
}


Keyword EncodingView::opcode() const noexcept
{
    return size_ ? keywords_[0] : Keyword::Undefined;
}

EncodingView EncodingView::child(int ord) const noexcept
{
    return subtree(child_idx(ord));
}

std::size_t EncodingView::child_idx(int ord) const noexcept
{
    auto const N = size();
    if (N == 0)
    {
        return 0;
    }
    std::size_t idx{N};

    if (ord < 0)
    {
        for (std::int64_t i = N-1; i >=0; --i)
        {
            if ((depths_[static_cast<std::size_t>(i)] - depths_[0]) == 1)
            {
                if (++ord >= 0) return static_cast<std::size_t>(i);
            }
        }
    }
    else
    {
        for (std::size_t i = 0; i < N; ++i)
        {
            if ((depths_[i] - depths_[0]) == 1)
            {
                if (--ord < 0) return i;
            }
        }
    }
    return idx;
}


bool EncodingView::is_const() const
{
    auto const a = keyword_attributes(opcode());
    if (a & attr::is_pipe && size() > 1)
    {
        {
            // TODO: make it safe (maybe move to Encoding init)
            for (std::size_t i = 0; i < size(); i++)
            {
                if (keyword_attributes(keywords_[i]) & attr::is_sideeffect)
                {
                    return false;
                }
            }
        }
        std::size_t next{1};
        auto st = traverse_siblings(next, next);
        if (st.is_const() || st.opcode() == Keyword::_Literal) return true;
        while(next < size())
        {
            st = traverse_siblings(next, next);
            if (st.is_const() && (st.opcode() != Keyword::_Literal))
            {
                return true;
            }
        }
        return false;
    }
    else if ((a & attr::is_juxt) && (size() > 1))
    {
        std::size_t next{1};
        while(next < size())
        {
            if (not traverse_siblings(next, next).is_const()) return false;
        }
        return true;
    }
    else if ((a & attr::is_overload) && (size() > 1))
    {
        return subtree(2).is_const();
    }
    else
    {
        return (a & attr::is_literal)
            || (a & attr::is_quote)
            || (a & attr::is_preproc)
            || (a & attr::is_noop)
            || (a & attr::is_error)
            || (a & attr::is_const)
            || (a & attr::is_internal);
    }
}

bool EncodingView::is_boolean() const
{
    auto const a = keyword_attributes(opcode());

    if(a & attr::is_literal && size() > 1)
    {
        return data_[1].get_type() == sol::type::boolean;
    }
    else if (a & attr::is_predicate)
    {
        return true;
    }
    else if (a & attr::is_overload && size() > 1)
    {
        return child(1).child(-1).is_boolean();
    }
    if (a & attr::is_pipe && size() > 1)
    {
        return child(-1).is_boolean();
    }
    return false;
}



EncodingView EncodingView::traverse_siblings(std::size_t const node, std::size_t& next) const noexcept
{
    next = size();
    if (node >= size())
    {
        return {};
    }
    std::size_t const node_depth = depths_[node];
    std::size_t offset {1};
    while (node + offset < size_)
    {
        if (depths_[node + offset] <= node_depth)
        {
            // TODO: test me
            next = node + offset;
            break;
        }
        ++offset;
    }
    return slice(node, offset);
}



std::string EncodingView::prettify() const
try
{
    std::string out;
    std::back_insert_iterator<std::string> sink(out);

    impl::ExpressionGrammar<std::back_insert_iterator<std::string>> gen;
    boost::spirit::karma::generate(sink, gen, *this);

    return out;
}
catch (std::exception const& e)
{
    return std::string("<Haikan prettify error: ") + e.what() + ">";
}

std::ostream& EncodingView::prettify_to(std::ostream& os) const
{
    boost::spirit::ostream_iterator sink(os);
    impl::ExpressionGrammar<boost::spirit::ostream_iterator> gen;
    boost::spirit::karma::generate(sink, gen, *this);

    return os;
}


void EncodingView::prettify_to(char* buff, std::size_t n) const
{
    if (n == 0)
    {
        return;
    }
    boost::iostreams::stream<boost::iostreams::array_sink> stream(buff, n);
    prettify_to(stream);
    stream.flush();
    auto const written = stream.tellp();
    buff[written < 0 ? n - 1 : std::min(static_cast<std::size_t>(written), n - 1)] = '\0';
}


}  // namespace impl
}  // namespace haikan
