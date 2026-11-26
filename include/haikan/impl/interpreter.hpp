/**
 * @file
 * @copyright (c) Copyright 2026 Oleksandr Khorolskyi
 * @license SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <boost/describe.hpp>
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

/** Controls where sequence pipelines are materialized. */
enum class EvaluationPolicy
{
    /** Preserve an evaluation boundary after every stream-producing keyword. */
    Eager,
    /** Fuse composable stages and materialize only at terminals or escape. */
    Lazy
};

class Interpreter
{
public:
    struct Frame;
    class Execution;

    using State = void (*)(Execution&);

    static void OnReturn(Execution&);
    static void OnReturnChild(Execution&);
    static void OnStreamPullSource(Execution&);
    static void OnStreamFail(Execution&);

private:

    static void OnEnter(Execution&);
    static void OnEvalParam(Execution&);
    static void OnResumeParam(Execution&);
    static void OnResolveArgs(Execution&);
    static void OnExecute(Execution&);
    static void OnDispatchHiOrd(Execution&);
    static void OnStreamApplyStage(Execution&);
    static void OnStreamResumeStage(Execution&);
    static void OnStreamMaterialize(Execution&);
    static void OnStreamMaterializeValue(Execution&);
    static void OnStreamMaterializeEnd(Execution&);
    static void OnStreamPopFrame(Execution&);

    // Return continuations for a consumer's outstanding element request.
    struct StreamRequest
    {
        State on_value;
        State on_end;
        State on_error;
    };

    void Step();

    sol::object Dispatch(Keyword const k, sol::object const& lhs, sol::object const& rhs) const;

public:

    struct Frame
    {
        std::shared_ptr<Encoding const> owned_expr{};
        EncodingView expr;
        sol::object value{lua::make_object(sol::nil)};
        State continuation {&Interpreter::OnEnter};
        std::size_t index{0};
        struct {
            sol::object lhs{lua::make_object(sol::nil)};
            sol::object rhs{lua::make_object(sol::nil)};
        } args;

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
        Frame& operator=(Frame &&) = default;
        ~Frame() = default;
    };

    // Keyword handlers can schedule work on the current frame without driving the VM.
    class Execution
    {
        friend class Interpreter;
        explicit Execution(Interpreter& vm) : vm_(vm) {}

        Interpreter& vm_;

    public:
        Frame& frame() noexcept { return vm_.stack_.front(); }
        sol::object& result() noexcept { return vm_.register_; }
        EvaluationPolicy policy() const noexcept { return vm_.policy_; }

        Frame& PushChild(Frame child, State resume);
        bool MaterializeInput(State continuation);
        bool ResumeValue(State resume, State fail = &Interpreter::OnReturn);

        template <State Value, State End, State Fail = &Interpreter::OnReturn>
        void RequestElement()
        {
            static constexpr StreamRequest request{Value, End, Fail};
            frame().stream.request = &request;
            frame().continuation = &Interpreter::OnStreamPullSource;
        }
    };

    Interpreter(sol::object arg, EncodingView expr, EvalContext ctx = {},
                EvaluationPolicy policy = EvaluationPolicy::Eager)
        : register_{std::move(arg)}, policy_{policy}
    {
        stack_.push_front(Frame{expr});
        stack_.front().logging.log = ctx.log;
        if (not register_.valid())
        {
            register_ = lua::make_object(sol::nil);
        }
    }

    Interpreter(sol::object arg, EncodingView expr, EvaluationPolicy policy)
        : Interpreter(std::move(arg), expr, EvalContext{}, policy)
    {
    }

    Interpreter(sol::object arg, Expression const& expr, EvalContext ctx = {},
                EvaluationPolicy policy = EvaluationPolicy::Eager)
        : Interpreter(std::move(arg), expr.encoding_view(), ctx, policy)
    {
    }

    Interpreter(sol::object arg, Expression const& expr, EvaluationPolicy policy)
        : Interpreter(std::move(arg), expr.encoding_view(), EvalContext{}, policy)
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
    EvaluationPolicy policy_;
    std::deque<Frame> stack_{};

    template <Keyword K>
    sol::object Evaluate(sol::object const& lhs, sol::object const& rhs) const;

};

namespace eval {

template <Keyword K>
void Evaluate(Interpreter::Execution& exec);

} // namespace eval

} // namespace impl
} // namespace haikan
