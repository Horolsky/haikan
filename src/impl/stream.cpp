/**
 * @file
 * @copyright (c) Copyright 2026 Oleksandr Khorolskyi
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include "haikan/impl/stream.hpp"

#include <cstdint>
#include <limits>
#include <utility>

extern "C"
{
#include <lauxlib.h>
#include <lua.h>
}

#include "haikan/error.hpp"
#include "haikan/impl/lua_state.hpp"
#include "haikan/null.hpp"

namespace haikan {
namespace impl {

bool is_materialized_sequence(sol::object const& value)
{
    auto const type = value.get_type();
    if (type == sol::type::table)
    {
        return true;
    }
    if (type != sol::type::userdata || value.is<error>()
        || value.is<haikan::null>() || value.is<std::shared_ptr<Stream>>())
    {
        return false;
    }
    lua_State* const state = value.lua_state();
    int const top = lua_gettop(state);
    value.push();
    int const value_index = lua_gettop(state);
    bool const has_length =
        luaL_getmetafield(state, value_index, "__len") != LUA_TNIL;
    lua_settop(state, value_index);
    bool const has_index =
        luaL_getmetafield(state, value_index, "__index") != LUA_TNIL;
    lua_settop(state, top);
    return has_length && has_index;
}

namespace {

class TableSource final : public StreamSource
{
public:
    explicit TableSource(sol::table table)
        : table_{std::move(table)}, size_{table_.size()}
    {
    }

    boost::optional<sol::object> pull() override
    {
        if (cancelled_ || index_ >= size_)
        {
            return boost::none;
        }
        ++index_;
        return sol::object{table_[index_]};
    }

    void cancel() noexcept override { cancelled_ = true; }

private:
    sol::table table_;
    std::size_t size_;
    std::size_t index_{0};
    bool cancelled_{false};
};


} // namespace

Stream::Consumer::Consumer(std::unique_ptr<StreamSource> source)
    : source_{std::move(source)}
{
}

Stream::Consumer::~Consumer()
{
    cancel();
}

boost::optional<sol::object> Stream::Consumer::pull()
{
    if (!source_)
    {
        return {};
    }
    boost::optional<sol::object> result = source_->pull();
    if (!result)
    {
        auto source = std::move(source_);
        source->finish();
        if (source_trace_)
        {
            source_trace_->complete = true;
        }
        for (auto const& stage : stages_)
        {
            if (stage.trace)
            {
                stage.trace->complete = true;
            }
        }
    }
    else if (source_trace_)
    {
        source_trace_->values.push_back(result.value());
    }
    return result;
}

void Stream::Consumer::cancel() noexcept
{
    if (source_)
    {
        auto source = std::move(source_);
        source->cancel();
    }
}

Stream::Stream(std::unique_ptr<StreamSource> source)
    : consumer_{new Consumer(std::move(source))}
{
}

Stream::Stream(std::unique_ptr<Consumer> consumer)
    : consumer_{std::move(consumer)}
{
}

std::unique_ptr<Stream::Consumer> Stream::claim()
{
    return std::move(consumer_);
}

std::shared_ptr<Stream> Stream::with_stage(
    EncodingView expression, std::size_t depth,
    StreamStage::Resume resume, bool trace)
{
    if (claimed())
    {
        return {};
    }
    StreamStage stage{
        resume, std::make_shared<Encoding const>(expression.freeze()), depth,
        trace ? EvalLog::make() : EvalLog{},
        trace ? std::make_shared<EvalLog::Sequence>() : nullptr};
    auto next = std::shared_ptr<Stream>(new Stream(std::unique_ptr<Consumer>{}));
    consumer_->stages_.push_back(std::move(stage));
    next->consumer_ = claim();
    return next;
}

std::shared_ptr<EvalLog::Sequence> Stream::trace() const noexcept
{
    if (!consumer_)
    {
        return {};
    }
    auto const& stages = consumer_->stages_;
    return stages.empty() ? consumer_->source_trace_ : stages.back().trace;
}

std::shared_ptr<EvalLog::Sequence> Stream::trace_source()
{
    if (!consumer_)
    {
        return {};
    }
    consumer_->source_trace_ = std::make_shared<EvalLog::Sequence>();
    return consumer_->source_trace_;
}

std::vector<StreamStage> const& Stream::stages() const noexcept
{
    static std::vector<StreamStage> const empty;
    return consumer_ ? consumer_->stages_ : empty;
}

std::shared_ptr<Stream> Stream::make(sol::table const& table)
{
    return Stream::make(std::make_unique<TableSource>(table));
}

std::shared_ptr<Stream> Stream::make(std::unique_ptr<StreamSource> source)
{
    return std::make_shared<Stream>(std::move(source));
}

std::shared_ptr<Stream> Stream::make(sol::object const& value)
{
    if (value.is<std::shared_ptr<Stream>>())
    {
        return value.as<std::shared_ptr<Stream>>();
    }
    if (is_materialized_sequence(value))
    {
        return Stream::make(value.as<sol::table>());
    }
    return {};
}

std::unique_ptr<Stream::Consumer> Stream::make_and_claim(sol::object const& value)
{
    auto stream = Stream::make(value);
    return stream ? stream->claim() : nullptr;
}


} // namespace impl
} // namespace haikan
