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
    // allow public pointers to state handlers but close invocation
    struct TransitionToken {};

public:
    struct Frame;

    using State = void (Interpreter::*)(TransitionToken);

    void OnEnter(TransitionToken);
    void OnEvalParam(TransitionToken);
    void OnResumeFrame(TransitionToken);
    void OnResolveArgs(TransitionToken);
    void OnExecute(TransitionToken);
    void OnDispatchHiOrd(TransitionToken);
    void OnReturn(TransitionToken);
    void OnMaterialize(TransitionToken);

private:

    bool MaterializeInput(State continuation);

    enum class PullStatus { Pending, Value, End, Error };
    PullStatus Pull(Frame& frame);

    void Step();

    sol::object Dispatch(Keyword const k, sol::object const& lhs, sol::object const& rhs) const;

public:

    struct Frame
    {
        std::shared_ptr<Encoding const> owned_expr{};
        EncodingView expr;
        sol::object value{lua::make_object(sol::nil)};
        State continuation {&Interpreter::OnEnter};
        std::size_t internal_state_index{0};
        struct {
            sol::object lhs{lua::make_object(sol::nil)};
            sol::object rhs{lua::make_object(sol::nil)};
            bool resolved{false};
        } args;

        struct
        {
            sol::object input_trace{lua::make_object(sol::nil)};
            std::shared_ptr<EvalLog::Sequence> input_sequence{};
            EvalLog log{};
            std::size_t depth_offset{0};
            std::shared_ptr<std::vector<EvalLog::Record>> deferred_children{};
        } logging;


        bool stream_stage_frame{false};
        bool standalone_materialization{false};
        struct
        {
            std::unique_ptr<Stream::Consumer> consumer{};

            sol::object value{lua::make_object(sol::nil)};
            std::size_t stage{0};
            bool has_value{false};
            bool waiting_stage{false};
            bool waiting_consumer{false};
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

    using Stack = std::deque<Frame>;

    Interpreter(sol::object arg, EncodingView expr, EvalContext ctx = {},
                EvaluationPolicy policy = EvaluationPolicy::Eager)
        : register_{std::move(arg)}, context_{ctx}, policy_{policy}
    {
        stack_.push_front(Frame{expr});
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
    EvalContext context_;
    EvaluationPolicy policy_;
    Stack stack_{};

    template <Keyword K>
    sol::object Evaluate(sol::object const& lhs, sol::object const& rhs) const;

    // Higher Order eval
    template <Keyword K>
    void Evaluate(Interpreter::Stack& stack);
};

} // namespace impl
} // namespace haikan
