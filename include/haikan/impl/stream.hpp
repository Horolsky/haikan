/**
 * @file
 * @copyright (c) Copyright 2026 Oleksandr Khorolskyi
 * @license SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstddef>
#include <memory>
#include <vector>

#include <boost/optional.hpp>

#define SOL_ALL_SAFETIES_ON
#define SOL_CHECK_ARGUMENTS
#include <sol/sol.hpp>

#include "haikan/impl/encoding.hpp"
#include "haikan/impl/eval_log.hpp"

namespace haikan {
namespace impl {

/// Whether a Lua value supports sequence length and indexing.
bool is_materialized_sequence(sol::object const& value);

class StreamSource
{
public:
    virtual ~StreamSource() = default;
    virtual boost::optional<sol::object> pull() = 0;
    /// Normal EOS finalization.
    virtual void finish() noexcept {}
    /// Abnormal or early termination.
    virtual void cancel() noexcept = 0;
};

struct StreamStage
{
    // Update the current element, or return false to drop it. A rejected
    // result containing an error terminates the pull.
    using Resume = bool (*)(sol::object& element, sol::object& result);

    Resume resume;
    std::shared_ptr<Encoding const> expression;
    std::size_t depth;
    EvalLog log{};
    std::shared_ptr<EvalLog::Sequence> trace{};
};


/// @brief A shared handle to an unclaimed single-pass sequence.
///
/// @details A materialized Lua table remains replayable: Stream::make(table) only creates
/// a cursor over the table and retains the table by handle. It does not copy its
/// elements. A StreamSource, on the other hand, is consumed at most once.
class Stream
{
public:
    class Consumer
    {
    public:
        Consumer(Consumer const&) = delete;
        Consumer& operator=(Consumer const&) = delete;
        ~Consumer();

        boost::optional<sol::object> pull();
        void cancel() noexcept;
        std::vector<StreamStage> const& stages() const noexcept { return stages_; }

    private:
        friend class Stream;
        explicit Consumer(std::unique_ptr<StreamSource> source);

        std::unique_ptr<StreamSource> source_;
        std::vector<StreamStage> stages_;
        std::shared_ptr<EvalLog::Sequence> source_trace_;
    };

    explicit Stream(std::unique_ptr<StreamSource> source);
    ~Stream() = default;

    Stream(Stream const&) = delete;
    Stream& operator=(Stream const&) = delete;
    Stream(Stream&&) noexcept = default;
    Stream& operator=(Stream&&) noexcept = default;

    bool claimed() const noexcept { return !consumer_; }

    /// Transfer consumption rights. Return nullptr if already claimed.
    std::unique_ptr<Consumer> claim();

    /// Transfer the cursor to a new pipeline with one additional stage.
    /// Return nullptr if the original handle is already claimed.
    std::shared_ptr<Stream> with_stage(
        EncodingView expression, std::size_t depth,
        StreamStage::Resume resume, bool trace);

    std::vector<StreamStage> const& stages() const noexcept;
    std::shared_ptr<EvalLog::Sequence> trace() const noexcept;
    std::shared_ptr<EvalLog::Sequence> trace_source();


    static std::shared_ptr<Stream> make(sol::table const& table);
    static std::shared_ptr<Stream> make(std::unique_ptr<StreamSource> source);
    /// Adapt a materialized collection or pass through a single-pass stream.
    static std::shared_ptr<Stream> make(sol::object const& value);

    static std::unique_ptr<Stream::Consumer> make_and_claim(sol::object const& value);

private:
    explicit Stream(std::unique_ptr<Consumer> consumer);
    std::unique_ptr<Consumer> consumer_;
};


} // namespace impl
} // namespace haikan
