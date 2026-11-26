#include "haikan/impl/interpreter.hpp"
#include "haikan/keywords.hpp"
#include "haikan/impl/expression.hpp"
#include "haikan/impl/operator_table.hpp"
#include "haikan/impl/type_registry.hpp"
#include "haikan/impl/keyword.hpp"
#include "haikan/error.hpp"
#include "haikan/null.hpp"

namespace haikan
{
namespace impl
{

namespace
{

sol::object stream_ownership_error()
{
    return lua::make_object(error("stream already claimed", "Stream"));
}

} // namespace

void Interpreter::OnEnter(TransitionToken)
{
    auto& frame = stack_.front();
    auto const kattr = keyword_attributes(frame.expr.opcode());
    if (!frame.stream_stage_frame)
    {
        frame.logging.log = stack_.size() == 1 ? context_.log : stack_[1].logging.log;
        frame.logging.depth_offset = stack_.size() == 1 ? 0 : stack_[1].logging.depth_offset;
    }
    if (frame.logging.log.stack)
    {
        if (register_.is<std::shared_ptr<Stream>>())
        {
            auto const stream = register_.as<std::shared_ptr<Stream>>();
            frame.logging.input_sequence = stream->trace();
            if (!frame.logging.input_sequence)
            {
                frame.logging.input_sequence = stream->trace_source();
            }
        }
        else
        {
            frame.logging.input_trace = register_;
        }
    }
    State const continuation = (kattr & attr::is_hiord)
        ? &Interpreter::OnDispatchHiOrd
        : &Interpreter::OnEvalParam;
    if (kattr & attr::accepts_stream)
    {
        // Some consumers can finish without pulling, but still require a valid stream.
        if (register_.is<std::shared_ptr<Stream>>()
            && register_.as<std::shared_ptr<Stream>>()->claimed())
        {
            register_ = stream_ownership_error();
        }
    }
    else if (MaterializeInput(continuation))
    {
        return;
    }
    frame.continuation = continuation;
}

void Interpreter::OnEvalParam(TransitionToken)
{
    auto& frame = stack_.front();
    auto const child = frame.expr.child(0);


    if (child.empty())
    {
        frame.continuation = &Interpreter::OnResolveArgs;
    }
    else
    {
        frame.value = std::exchange(
            register_, lua::make_object(sol::nil)
        );

        frame.continuation = &Interpreter::OnResumeFrame;
        stack_.push_front(Frame(child));
    }
}

void Interpreter::OnResumeFrame(TransitionToken)
{
    auto& frame = stack_.front();
    if (frame.standalone_materialization)
    {
        // Pull() suspended this boundary while evaluating a pipeline stage.
        // A stage may itself produce a stream; finish that nested value before
        // handing it to the stage resume callback.
        if (MaterializeInput(&Interpreter::OnMaterialize))
        {
            return;
        }
        frame.continuation = &Interpreter::OnMaterialize;
        return;
    }
    auto const kattr = keyword_attributes(frame.expr.opcode());
    State const continuation = (kattr & attr::is_hiord)
        ? (&Interpreter::OnDispatchHiOrd)
        : (&Interpreter::OnResolveArgs);
    bool const requires_materialized_result =
        frame.stream.waiting_stage || frame.stream.waiting_consumer
        || !(kattr & attr::accepts_stream);
    // Check the materialized result at the same resume point as an eager child result.
    if (requires_materialized_result && MaterializeInput(&Interpreter::OnResumeFrame))
    {
        return;
    }
    frame.continuation = continuation;
}

void Interpreter::OnResolveArgs(TransitionToken)
{
    auto& frame = stack_.front();
    auto const child = frame.expr.child(0);
    auto const kattr = keyword_attributes(frame.expr.opcode());
    if (kattr & (attr::is_literal | attr::is_preproc))
    {
        frame.args.lhs = register_;
        frame.args.rhs = frame.expr.data();
        frame.args.resolved = true;
    }
    else if (kattr & attr::is_binary)
    {
        if (!child.empty())
        {
            frame.args.lhs = frame.value;
            frame.args.rhs = register_;
        }
        else if (register_.get_type() == sol::type::table
                 || (register_.get_type() == sol::type::userdata
                     && !register_.is<haikan::null>()
                     && !register_.is<error>()))
        {
            sol::table const args = register_.as<sol::table>();
            frame.args.lhs = args[1];
            frame.args.rhs = args[2];
        }
        else
        {
            frame.args.lhs = register_;
            frame.args.rhs = lua::make_object(sol::nil);
        }
        frame.args.resolved = true;
    }

    frame.continuation = &Interpreter::OnExecute;
}

void Interpreter::OnExecute(TransitionToken)
{
    auto& frame = stack_.front();
    frame.continuation = &Interpreter::OnReturn;

    sol::object lhs, rhs;
    if (frame.args.resolved)
    {
        lhs = frame.args.lhs;
        rhs = frame.args.rhs;
    }
    else
    {
        lhs = register_;
        rhs = lua::make_object(sol::nil);
    }

    // handle error

    Keyword const k = frame.expr.opcode();
    auto const kattr = keyword_attributes(k);

    if (kattr & attr::is_operator)
    {
        register_ = OperatorRegistry::get(lhs, rhs)
            .map([&](OperatorTable op){ return op.apply(k, lhs, rhs); })
            .value_or_eval([k](){
                return lua::make_object(error("invalid operands", keyword_to_str(k)));
            });
    }
    else
    {
        register_ = Dispatch(k, lhs, rhs);
    }
}


void Interpreter::OnReturn(TransitionToken)
{
    auto& frame = stack_.front();
    bool const boundary = policy_ == EvaluationPolicy::Eager || stack_.size() == 1;
    if (boundary && register_.is<std::shared_ptr<Stream>>())
    {
        MaterializeInput(&Interpreter::OnReturn);
        return;
    }

    Keyword const k = frame.expr.opcode();
    auto const kattr = keyword_attributes(k);
    if (frame.logging.log.stack && !(kattr & (attr::is_literal | attr::is_const | attr::is_quote)))
    {
        EvalLog::Record record{
            Expression(frame.expr.freeze()), frame.logging.input_trace, register_,
            frame.logging.depth_offset + frame.expr.depth_offset(),
            frame.logging.input_sequence, nullptr, frame.logging.deferred_children};
        if (register_.is<std::shared_ptr<Stream>>())
        {
            auto const stream = register_.as<std::shared_ptr<Stream>>();
            record.result_sequence = k == Keyword::Arange
                ? stream->trace_source() : stream->trace();
            record.result = lua::make_object(sol::nil);
        }
        frame.logging.log.stack->push_back(std::move(record));
    }
    stack_.pop_front();
}

void Interpreter::OnMaterialize(TransitionToken)
{
    auto& frame = stack_.front();
    for (;;)
    {
        PullStatus const status = Pull(frame);
        if (status == PullStatus::Pending)
        {
            return;
        }
        if (status == PullStatus::Error)
        {
            if (frame.standalone_materialization)
            {
                stack_.pop_front();
                return;
            }
            frame.continuation = &Interpreter::OnReturn;
            return;
        }
        if (status == PullStatus::End)
        {
            register_ = frame.value;
            frame.stream.consumer.reset();
            if (frame.standalone_materialization)
            {
                stack_.pop_front();
                return;
            }
            frame.continuation = &Interpreter::OnReturn;
            return;
        }
        frame.value.as<sol::table>()[++frame.internal_state_index] = register_;
    }
}

bool Interpreter::MaterializeInput(State const continuation)
{
    if (!register_.is<std::shared_ptr<Stream>>())
    {
        return false;
    }

    auto& consumer = stack_.front();
    consumer.continuation = continuation;
    auto cursor = register_.as<std::shared_ptr<Stream>>()->claim();
    if (!cursor)
    {
        register_ = stream_ownership_error();
        return true;
    }
    Frame boundary{EncodingView(), &Interpreter::OnMaterialize};
    boundary.stream.consumer = std::move(cursor);
    boundary.value = lua::create_table(0, 0);
    boundary.logging.log = consumer.logging.log;
    boundary.logging.depth_offset = consumer.logging.depth_offset;
    boundary.standalone_materialization = true;
    stack_.push_front(std::move(boundary));
    return true;
}


void Interpreter::Step()
{
    auto& frame = stack_.front();
    if (register_.is<error>() && !frame.standalone_materialization
        && frame.continuation != &Interpreter::OnEnter && frame.continuation != &Interpreter::OnReturn)
    {
        auto const keyword = frame.expr.opcode();
        // Pipe routes the error to later steps so a handler can still see it.
        // D and IsErr handle input errors, not failures in their own operands.
        if ((frame.continuation == &Interpreter::OnEvalParam
             || frame.continuation == &Interpreter::OnResolveArgs
             || frame.continuation == &Interpreter::OnExecute)
            && (keyword == Keyword::D || keyword == Keyword::IsErr))
        {
            // These keywords explicitly inspect an error received as input.
        }
        else if (keyword != Keyword::Pipe)
        {
            if (frame.stream.consumer)
            {
                frame.stream.consumer->cancel();
            }
            frame.continuation = &Interpreter::OnReturn;
        }
    }
    (this->*frame.continuation)(TransitionToken{});
}

Interpreter::PullStatus Interpreter::Pull(Frame& frame)
{
    auto const fail = [&]() {
        frame.stream.consumer->cancel();
        frame.stream.has_value = false;
        return PullStatus::Error;
    };
    auto const fail_nil = [&]() {
        register_ = lua::make_object(error("nil stream element", "Stream"));
        return fail();
    };

    auto const& stages = frame.stream.consumer->stages();

    // Retry when a stage filters out the current value without suspending.
    for (;;)
    {
        if (frame.stream.waiting_stage)
        {
            frame.stream.waiting_stage = false;
            StreamStage const& stage = stages[frame.stream.stage - 1];
            if (register_.is<error>())
            {
                return fail();
            }
            if (!stage.resume(frame.stream.value, register_))
            {
                if (register_.is<error>())
                {
                    return fail();
                }
                frame.stream.has_value = false;
                frame.stream.stage = 0;
                continue;
            }
            if (frame.stream.value == sol::nil)
            {
                return fail_nil();
            }
            if (stage.trace)
            {
                stage.trace->values.push_back(frame.stream.value);
            }
        }

        if (!frame.stream.has_value)
        {
            boost::optional<sol::object> pulled = frame.stream.consumer->pull();
            if (!pulled)
            {
                return PullStatus::End;
            }
            frame.stream.value = std::move(pulled.value());
            frame.stream.has_value = true;
            frame.stream.stage = 0;
            if (frame.stream.value == sol::nil)
            {
                return fail_nil();
            }
            if (frame.stream.value.is<error>())
            {
                register_ = frame.stream.value;
                return fail();
            }
        }

        if (frame.stream.stage < stages.size())
        {
            StreamStage const& stage = stages[frame.stream.stage++];
            register_ = frame.stream.value;
            frame.stream.waiting_stage = true;
            frame.continuation = &Interpreter::OnResumeFrame;
            stack_.push_front(Frame(EncodingView(*stage.expression)));
            auto& child = stack_.front();
            child.stream_stage_frame = true;
            child.logging.log = stage.log.stack ? stage.log : frame.logging.log;
            child.logging.depth_offset = stage.depth;
            return PullStatus::Pending;
        }

        register_ = frame.stream.value;
        frame.stream.has_value = false;
        frame.stream.stage = 0;
        return PullStatus::Value;
    }
}


} // namespace impl
} // namespace haikan
