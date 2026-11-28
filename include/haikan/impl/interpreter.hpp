/**
 * @file
 * @copyright (c) Copyright 2026 Oleksandr Khorolskyi
 * @license SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <boost/describe.hpp>
#include <cstdint>
#include <memory>


#define SOL_ALL_SAFETIES_ON
#define SOL_CHECK_ARGUMENTS
#include <sol/sol.hpp>

#include "haikan/impl/lua_state.hpp"
#include "haikan/impl/expression.hpp"
#include "haikan/impl/eval_context.hpp"
#include "haikan/logger.hpp"
#include "haikan/impl/type_registry.hpp"
#include "haikan/impl/stream.hpp"


namespace haikan {
namespace impl {

// Ready: continue the current handler. Scheduled: stop; the next Step owns control.
enum class TransitionResult { Ready, Scheduled };

bool read_binary_operands(sol::object const& value, sol::object& lhs, sol::object& rhs,
                          bool exact_pair = false);

class Interpreter
{
    void Step();

public:
    struct Frame;
    class Execution;
    class StepToken
    {
        friend void Interpreter::Step();

        StepToken() noexcept {}

    public:
        StepToken(StepToken const&) = delete;
        StepToken(StepToken&&) = delete;
        StepToken& operator=(StepToken const&) = delete;
        StepToken& operator=(StepToken&&) = delete;
    };

    using Transition = void(StepToken, Execution&);
    using State = Transition*;

    static Transition OnReturn;
    static Transition OnReturnChild;
    static Transition OnStreamPullSource;
    static Transition OnStreamFail;
    static Transition OnNotImplemented;

private:

    static Transition OnEnter;
    static Transition OnEvalInput;
    static Transition OnExecute;
    static Transition OnStreamApplyStage;
    static Transition OnStreamResumeStage;
    static Transition OnStreamMaterializeValue;
    static Transition OnStreamMaterializeEnd;
    static Transition OnStreamPopFrame;


    static State SelectHiOrd(Keyword const);

    // Return continuations for a consumer's outstanding element request.
    struct StreamRequest
    {
        State on_value;
        State on_end;
        State on_error;
    };


    sol::object Dispatch(Keyword const k, sol::object const& lhs, sol::object const& rhs) const;

public:

    struct Frame
    {
        std::shared_ptr<Encoding const> owned_expr{};
        EncodingView const expr;
        sol::object value{lua::make_object(sol::nil)};
    private:
        friend class Interpreter;
        friend class Execution;
        // Immutable metadata for the lifetime of this expression frame.
        Keyword const opcode_{expr.opcode()};
        std::uint32_t const attributes_{keyword_attributes(opcode_)};
        State continuation {&Interpreter::OnEnter};

    public:
        Keyword opcode() const noexcept { return opcode_; }
        std::uint32_t attributes() const noexcept { return attributes_; }

        std::size_t index{0};

        struct
        {
            sol::object input_trace{lua::make_object(sol::nil)};
            std::shared_ptr<EvalLog::Sequence> input_sequence{};
            EvalLog log{};
            std::size_t depth_offset{0};
            std::shared_ptr<std::vector<EvalLog::Record>> deferred_children{};
        } logging;


        struct
        {
            std::unique_ptr<Stream::Consumer> consumer{};
            sol::object value{lua::make_object(sol::nil)};
            std::size_t stage{0};
            StreamRequest const* request{nullptr};
        } stream;


        Frame(EncodingView e, sol::object v, State const s)
            : expr{e}
            , value{v}
            , continuation{s}
        {
        }

        Frame(Encoding e, sol::object v, State const s)
            : owned_expr{std::make_shared<Encoding>(std::move(e))}
            , expr{*owned_expr}
            , value{std::move(v)}
            , continuation{s}
        {
        }

        Frame() : Frame(EncodingView(), lua::make_object(sol::nil), &Interpreter::OnEnter) {}
        Frame(EncodingView e) : Frame(e, lua::make_object(sol::nil), &Interpreter::OnEnter) {}
        Frame(EncodingView e, State const s) : Frame(e, lua::make_object(sol::nil), s) {}
        Frame(Encoding e) : Frame(std::move(e), lua::make_object(sol::nil), &Interpreter::OnEnter) {}

        Frame(Frame const&) = delete;
        Frame(Frame &&) = default;
        Frame& operator=(Frame const&) = delete;
        Frame& operator=(Frame &&) = delete;
        ~Frame() = default;
    };

    // Keyword handlers can schedule work on the current frame without driving the VM.
    class Execution
    {
        friend class Interpreter;
        explicit Execution(Interpreter& vm) : vm_(vm) {}

        Interpreter& vm_;

        // Raw pop: completion handlers must perform logging/result updates first.
        void Pop() noexcept { vm_.stack_.pop_front(); }

    public:
        Frame& frame() noexcept { return vm_.stack_.front(); }
        sol::object& result() noexcept { return vm_.register_; }

        // Primitive control transitions (rewrite, push, pop).
        void Next(State next) noexcept { frame().continuation = next; }
        Frame& Push(Frame child, State resume);

        [[nodiscard]] TransitionResult MaterializeInput(State continuation);
        [[nodiscard]] TransitionResult ResumeValue(State resume, State fail = &Interpreter::OnReturn);

        template <State Value, State End, State Fail = &Interpreter::OnReturn>
        void RequestElement()
        {
            static constexpr StreamRequest request{Value, End, Fail};
            frame().stream.request = &request;
            Next(&Interpreter::OnStreamPullSource);
        }
    };

    Interpreter(sol::object arg, EncodingView expr, EvalContext ctx = {})
        : register_{std::move(arg)}
    {
        stack_.push_front(Frame{expr});
        stack_.front().logging.log = ctx.log;
        if (not register_.valid())
        {
            register_ = lua::make_object(sol::nil);
        }
    }

    Interpreter(sol::object arg, Expression const& expr, EvalContext ctx = {})
        : Interpreter(std::move(arg), expr.encoding_view(), ctx)
    {
    }


    sol::object evaluate()
    {
        while (!stack_.empty())
        {
            Step();
        }
        return register_;
    }

private:

    sol::object register_;
    std::deque<Frame> stack_{};

    template <Keyword K>
    sol::object Evaluate(sol::object const& lhs, sol::object const& rhs) const;

};

namespace eval {

template <Keyword K>
Interpreter::Transition OnEvaluate;

} // namespace eval

} // namespace impl
} // namespace haikan
