/**
 * @file
 * @copyright (c) Copyright 2022-2023 Volvo Car Corporation
 * @copyright (c) Copyright 2024-2025 Zenseact AB
 * @copyright (c) Copyright 2026 Oleksandr Khorolskyi
 * @license SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <algorithm>
#include <iterator>
#include <list>
#include <ostream>
#include <string>
#include <vector>

#include <boost/json.hpp>

#include "haikan/impl/keyword.hpp"
#include "haikan/impl/keyword_attributes.hpp"
#include "haikan/impl/keyword_grammar.hpp"
#include "haikan/impl/expression_parameter.hpp"

#define SOL_ALL_SAFETIES_ON
#define SOL_CHECK_ARGUMENTS
#include <sol/sol.hpp>

namespace haikan {
namespace impl {

class EncodingView;

struct Encoding
{
    std::vector<Keyword> keywords_;
    std::vector<std::size_t> depths_;
    std::vector<sol::object> data_;

    Encoding() = default;

    explicit Encoding(Keyword const& keyword);

    /// Input carrying the Haikan serialization marker is decoded strictly.
    explicit Encoding(sol::object value, sol::object* decode_error = nullptr);
    static bool has_serialized_fields(sol::table const& table);
    static constexpr lua_Integer serialization_version = 1;


    Encoding(Keyword const& keyword, std::move_iterator<Encoding const*> begin, std::move_iterator<Encoding const*> const end);

    template <template <class...> class Container>
    Encoding(Keyword const& keyword, Container<Encoding> subexpressions)
        : Encoding(keyword, std::make_move_iterator(subexpressions.begin()), std::make_move_iterator(subexpressions.end()))
    {
    }

    Encoding(Keyword const& keyword, std::initializer_list<Encoding> subexpressions)
        : Encoding(keyword, std::make_move_iterator(subexpressions.begin()), std::make_move_iterator(subexpressions.end()))
    {
    }

    std::size_t size() const;

    bool operator==(Encoding const& o) const;

    bool operator!=(Encoding const& o) const;

    void push_back(Keyword const& k, std::size_t const d, sol::object v);

    void append_to_root(Encoding tail);

    /// Append a borrowed subtree without first materializing an Encoding.
    void append_to_root(EncodingView tail);

    /// Single-pass preprocessing, return true if no multipass tokens left
    bool preprocess();

    /// Deepcopy Lua data
    Encoding clone() const;

    bool empty() const
    {
        return keywords_.empty();
    }

    sol::object to_object() const;

};

/// Exact marker check; unlike sol's generic usertype check, rejects unrelated userdata.
bool is_native_encoding(sol::object const& value) noexcept;
bool is_native_encoding(lua_State* state, int index) noexcept;

class EncodingView
{
public:
    struct ExprRow
    {
        Keyword keyword;
        std::size_t depth;
        sol::object const* data;
        std::size_t index;
    };

    class Iterator
    {
    public:
        using iterator_category = std::random_access_iterator_tag;
        using value_type = ExprRow;
        using difference_type = std::ptrdiff_t;
        using pointer = void;
        using reference = ExprRow;

        Iterator(Keyword const* k, std::size_t const* d, sol::object const* v,
                 std::size_t index, std::size_t offset)
            : keywords_(k), depths_(d), data_(v), index_(index), offset_(offset) {}

        reference operator*() const { return {keywords_[index_], depths_[index_] - depths_[0], &data_[index_], index_ + offset_}; }
        Iterator& operator++() { ++index_; return *this; }
        Iterator operator++(int) { auto copy = *this; ++*this; return copy; }
        Iterator& operator--() { --index_; return *this; }
        Iterator operator--(int) { auto copy = *this; --*this; return copy; }
        Iterator& operator+=(difference_type n) { index_ += n; return *this; }
        Iterator& operator-=(difference_type n) { index_ -= n; return *this; }
        reference operator[](difference_type n) const { return *(*this + n); }
        Iterator operator+(difference_type n) const { return {keywords_, depths_, data_, index_ + n, offset_}; }
        Iterator operator-(difference_type n) const { return {keywords_, depths_, data_, index_ - n, offset_}; }
        difference_type operator-(Iterator const& o) const { return static_cast<difference_type>(index_) - static_cast<difference_type>(o.index_); }
        bool operator==(Iterator const& o) const { return index_ == o.index_; }
        bool operator!=(Iterator const& o) const { return !(*this == o); }
        bool operator<(Iterator const& o) const { return index_ < o.index_; }
        bool operator<=(Iterator const& o) const { return index_ <= o.index_; }
        bool operator>(Iterator const& o) const { return index_ > o.index_; }
        bool operator>=(Iterator const& o) const { return index_ >= o.index_; }

    private:
        Keyword const* keywords_;
        std::size_t const* depths_;
        sol::object const* data_;
        std::size_t index_;
        std::size_t offset_;
    };

    using const_iterator = Iterator;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;

    EncodingView() = default;
    EncodingView(Encoding&&) = delete;
    EncodingView(Keyword const* keywords, std::size_t const* depths, sol::object const* data,
                 std::size_t size, std::size_t index_offset) noexcept;
    EncodingView(Encoding const& encoding) noexcept;

    const_iterator begin() const { return {keywords_, depths_, data_, 0, index_offset_}; }
    const_iterator end() const { return {keywords_, depths_, data_, size_, index_offset_}; }
    const_iterator cbegin() const { return begin(); }
    const_iterator cend() const { return end(); }
    const_reverse_iterator rbegin() const { return const_reverse_iterator(end()); }
    const_reverse_iterator rend() const { return const_reverse_iterator(begin()); }

    std::size_t size() const noexcept { return size_; }
    bool empty() const noexcept { return size_ == 0; }
    std::size_t index_offset() const noexcept { return index_offset_; }
    std::size_t depth_offset() const noexcept { return depths_ ? depths_[0] : 0; }
    ExprRow front() const;
    ExprRow back() const;
    ExprRow at(std::size_t i) const;
    ExprRow operator[](std::size_t i) const { return at(i); }

    bool operator==(EncodingView const& o) const;
    bool operator!=(EncodingView const& o) const { return !(*this == o); }

    Keyword opcode() const noexcept;

    /// Hard-copy of current view as a standalone encoding
    Encoding freeze() const;

    sol::object to_object() const;

    /// Return a scalar payload directly, or an owned native expression value.
    sol::object to_value() const;

    boost::json::value to_json() const;

    /// Return subexpresion at start index + offset
    EncodingView slice(std::size_t start, std::size_t offset) const noexcept;

    /// Subtree node at given AST index
    EncodingView subtree(std::size_t node) const noexcept;

    /// @brief Traverse sibling nodes
    /// @param node node index
    /// @param next_out next sibling index, or this->size() if none
    /// @return EncodingView of subtree at given node idx
    EncodingView traverse_siblings(std::size_t node, std::size_t& next_out) const noexcept;

    std::vector<EncodingView> children() const;

    /// AST node arity
    std::size_t arity() const noexcept;


    // AST index of child node at given ordinal
    std::size_t child_idx(int ord) const noexcept;

    // Child node at given ordinal
    EncodingView child(int ord) const noexcept;

    bool is_const() const;
    bool is_boolean() const;

    /// Node data or nil if empty
    sol::object data() const noexcept
    {
        return data_ ? *data_ : sol::nil;
    }


    std::string prettify() const;
    std::ostream& prettify_to(std::ostream& os) const;
    void prettify_to(char* buff, std::size_t n) const;
    template <std::size_t N>
    void prettify_to(char (&buff)[N]) const
    {
        prettify_to(buff, N);
    }

private:
    Keyword const* keywords_ = nullptr;
    std::size_t const* depths_ = nullptr;
    sol::object const* data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t index_offset_ = 0;
};

}  // namespace impl
}  // namespace haikan
