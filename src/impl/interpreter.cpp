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

void Interpreter::OnEnter(Execution& exec)
{
    auto& result = exec.result();
    auto& frame = exec.frame();
    auto const kattr = keyword_attributes(frame.expr.opcode());
    if (frame.logging.log.stack)
    {
        if (result.is<std::shared_ptr<Stream>>())
        {
            auto const stream = result.as<std::shared_ptr<Stream>>();
            frame.logging.input_sequence = stream->trace();
            if (!frame.logging.input_sequence)
            {
                frame.logging.input_sequence = stream->trace_source();
            }
        }
        else
        {
            frame.logging.input_trace = result;
        }
    }
    State const continuation = (kattr & attr::is_hiord)
        ? &Interpreter::OnDispatchHiOrd
        : &Interpreter::OnEvalParam;
    if (kattr & attr::accepts_stream)
    {
        // Some consumers can finish without pulling, but still require a valid stream.
        if (result.is<std::shared_ptr<Stream>>()
            && result.as<std::shared_ptr<Stream>>()->claimed())
        {
            result = stream_ownership_error();
        }
    }
    else if (exec.MaterializeInput(continuation))
    {
        return;
    }
    frame.continuation = continuation;
}

void Interpreter::OnEvalParam(Execution& exec)
{
    auto& result = exec.result();
    auto& frame = exec.frame();
    if (result.is<error>()
        && frame.expr.opcode() != Keyword::D && frame.expr.opcode() != Keyword::IsErr)
    {
        frame.continuation = &Interpreter::OnReturn;
        return;
    }
    auto const child = frame.expr.child(0);


    if (child.empty())
    {
        frame.continuation = &Interpreter::OnResolveArgs;
    }
    else
    {
        frame.value = std::exchange(
            result, lua::make_object(sol::nil)
        );

        exec.PushChild(Frame(child), &Interpreter::OnResumeParam);
    }
}

void Interpreter::OnResumeParam(Execution& exec)
{
    if (exec.ResumeValue(&Interpreter::OnResumeParam))
    {
        exec.frame().continuation = &Interpreter::OnResolveArgs;
    }
}

void Interpreter::OnReturnChild(Execution& exec)
{
    if (exec.ResumeValue(&Interpreter::OnReturnChild))
    {
        exec.frame().continuation = &Interpreter::OnReturn;
    }
}

void Interpreter::OnResolveArgs(Execution& exec)
{
    auto& result = exec.result();
    auto& frame = exec.frame();
    auto const child = frame.expr.child(0);
    auto const kattr = keyword_attributes(frame.expr.opcode());
    if (kattr & (attr::is_literal | attr::is_preproc))
    {
        frame.args.lhs = result;
        frame.args.rhs = frame.expr.data();
    }
    else if (kattr & attr::is_binary)
    {
        if (!child.empty())
        {
            frame.args.lhs = frame.value;
            frame.args.rhs = result;
        }
        else if (result.get_type() == sol::type::table
                 || (result.get_type() == sol::type::userdata
                     && !result.is<haikan::null>()
                     && !result.is<error>()))
        {
            sol::table const args = result.as<sol::table>();
            frame.args.lhs = args[1];
            frame.args.rhs = args[2];
        }
        else
        {
            frame.args.lhs = result;
            frame.args.rhs = lua::make_object(sol::nil);
        }
    }
    else
    {
        frame.args.lhs = result;
    }

    frame.continuation = &Interpreter::OnExecute;
}

void Interpreter::OnExecute(Execution& exec)
{
    auto& result = exec.result();
    auto& frame = exec.frame();
    frame.continuation = &Interpreter::OnReturn;

    auto const& lhs = frame.args.lhs;
    auto const& rhs = frame.args.rhs;

    Keyword const k = frame.expr.opcode();
    auto const kattr = keyword_attributes(k);

    if (kattr & attr::is_operator)
    {
        result = OperatorRegistry::get(lhs, rhs)
            .map([&](OperatorTable op){ return op.apply(k, lhs, rhs); })
            .value_or_eval([k](){
                return lua::make_object(error("invalid operands", keyword_to_str(k)));
            });
    }
    else
    {
        result = exec.vm_.Dispatch(k, lhs, rhs);
    }
}


void Interpreter::OnReturn(Execution& exec)
{
    auto& result = exec.result();
    auto& frame = exec.frame();
    bool const boundary = exec.policy() == EvaluationPolicy::Eager || exec.vm_.stack_.size() == 1;
    if (boundary && result.is<std::shared_ptr<Stream>>())
    {
        exec.MaterializeInput(&Interpreter::OnReturn);
        return;
    }

    Keyword const k = frame.expr.opcode();
    auto const kattr = keyword_attributes(k);
    if (frame.logging.log.stack && !(kattr & (attr::is_literal | attr::is_const | attr::is_quote)))
    {
        EvalLog::Record record{
            Expression(frame.expr.freeze()), frame.logging.input_trace, result,
            frame.logging.depth_offset + frame.expr.depth_offset(),
            frame.logging.input_sequence, nullptr, frame.logging.deferred_children};
        if (result.is<std::shared_ptr<Stream>>())
        {
            auto const stream = result.as<std::shared_ptr<Stream>>();
            record.result_sequence = k == Keyword::Arange
                ? stream->trace_source() : stream->trace();
            record.result = lua::make_object(sol::nil);
        }
        frame.logging.log.stack->push_back(std::move(record));
    }
    exec.vm_.stack_.pop_front();
}

Interpreter::Frame& Interpreter::Execution::PushChild(Frame child, State const resume)
{
    auto& parent = frame();
    child.logging.log = parent.logging.log;
    child.logging.depth_offset = parent.logging.depth_offset;
    parent.continuation = resume;
    vm_.stack_.push_front(std::move(child));
    return frame();
}

bool Interpreter::Execution::ResumeValue(State const resume, State const fail)
{
    if (result().is<error>())
    {
        frame().continuation = fail;
        return false;
    }
    // A lazy stream result can suspend the same handler again while it materializes.
    return !MaterializeInput(resume);
}

bool Interpreter::Execution::MaterializeInput(State const continuation)
{
    if (!result().is<std::shared_ptr<Stream>>())
    {
        return false;
    }

    auto cursor = result().as<std::shared_ptr<Stream>>()->claim();
    if (!cursor)
    {
        result() = stream_ownership_error();
        frame().continuation = continuation;
        return true;
    }

    Frame boundary{EncodingView{}, &Interpreter::OnStreamMaterialize};
    boundary.stream.consumer = std::move(cursor);
    boundary.value = lua::create_table(0, 0);
    PushChild(std::move(boundary), continuation);
    return true;
}

void Interpreter::OnStreamMaterialize(Execution& exec)
{
    exec.RequestElement<&Interpreter::OnStreamMaterializeValue, &Interpreter::OnStreamMaterializeEnd,
                   &Interpreter::OnStreamPopFrame>();
}

void Interpreter::OnStreamMaterializeValue(Execution& exec)
{
    auto& frame = exec.frame();
    frame.value.as<sol::table>()[++frame.index] = exec.result();
    frame.continuation = &Interpreter::OnStreamPullSource;
}

void Interpreter::OnStreamMaterializeEnd(Execution& exec)
{
    exec.result() = std::move(exec.frame().value);
    exec.vm_.stack_.pop_front();
}

void Interpreter::OnStreamPopFrame(Execution& exec)
{
    exec.vm_.stack_.pop_front();
}

void Interpreter::Step()
{
    Execution exec(*this);
    exec.frame().continuation(exec);
}

void Interpreter::OnStreamPullSource(Execution& exec)
{
    auto& result = exec.result();
    auto& frame = exec.frame();
    auto& stream = frame.stream;
    auto pulled = stream.consumer->pull();
    if (!pulled)
    {
        frame.continuation = stream.request->on_end;
        return;
    }

    if (*pulled == sol::nil)
    {
        result = lua::make_object(error("nil stream element", "Stream"));
        frame.continuation = &Interpreter::OnStreamFail;
        return;
    }
    if (pulled->is<error>())
    {
        result = std::move(*pulled);
        frame.continuation = &Interpreter::OnStreamFail;
        return;
    }

    stream.value = std::move(*pulled);
    stream.stage = 0;
    frame.continuation = &Interpreter::OnStreamApplyStage;
}

void Interpreter::OnStreamApplyStage(Execution& exec)
{
    auto& result = exec.result();
    auto& frame = exec.frame();
    auto& stream = frame.stream;
    auto const& stages = stream.consumer->stages();
    if (stream.stage == stages.size())
    {
        result = std::move(stream.value);
        frame.continuation = stream.request->on_value;
        return;
    }

    auto const& stage = stages[stream.stage];
    result = stream.value;
    auto& child = exec.PushChild(Frame(EncodingView(*stage.expression)), &Interpreter::OnStreamResumeStage);
    if (stage.log.stack)
    {
        child.logging.log = stage.log;
    }
    child.logging.depth_offset = stage.depth;
}

void Interpreter::OnStreamResumeStage(Execution& exec)
{
    auto& result = exec.result();
    if (!exec.ResumeValue(&Interpreter::OnStreamResumeStage, &Interpreter::OnStreamFail))
    {
        return;
    }

    auto& frame = exec.frame();
    auto& stream = frame.stream;
    auto const& stage = stream.consumer->stages()[stream.stage];
    if (!stage.resume(stream.value, result))
    {
        frame.continuation = result.is<error>()
            ? &Interpreter::OnStreamFail : &Interpreter::OnStreamPullSource;
        return;
    }
    if (stream.value == sol::nil)
    {
        result = lua::make_object(error("nil stream element", "Stream"));
        frame.continuation = &Interpreter::OnStreamFail;
        return;
    }
    if (stage.trace)
    {
        stage.trace->values.push_back(stream.value);
    }
    ++stream.stage;
    frame.continuation = &Interpreter::OnStreamApplyStage;
}

void Interpreter::OnStreamFail(Execution& exec)
{
    auto& frame = exec.frame();
    frame.stream.consumer->cancel();
    frame.continuation = frame.stream.request->on_error;
}


} // namespace impl
} // namespace haikan
