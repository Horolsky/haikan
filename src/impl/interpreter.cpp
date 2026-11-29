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

bool read_binary_operands(sol::object const& value, sol::object& lhs, sol::object& rhs,
                          bool const exact_pair)
{
    if (!is_materialized_sequence(value))
    {
        return false;
    }
    sol::table const args = value.as<sol::table>();
    if (value.get_type() == sol::type::userdata)
    {
        auto const size = args.size();
        if (size < 2 || (exact_pair && size != 2))
        {
            return false;
        }
    }
    else if (exact_pair)
    {
        std::size_t size = 0;
        for (auto const& item : args)
        {
            (void)item;
            if (++size > 2)
            {
                return false;
            }
        }
        if (size != 2)
        {
            return false;
        }
        lhs = lua::raw_lookup(args, 1);
        rhs = lua::raw_lookup(args, 2);
        return true;
    }
    sol::object first = args[1];
    rhs = args[2];
    lhs = std::move(first);
    return true;
}


void Interpreter::OnNotImplemented(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    exec.result() = lua::make_object(error("not implemented", keyword_to_str(frame.opcode())));
    exec.Next(&Interpreter::OnReturn);
}

void Interpreter::OnEnter(StepToken, Execution& exec)
{
    auto& result = exec.result();
    auto& frame = exec.frame();
    auto const kattr = frame.attributes();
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
    if (kattr & attr::accepts_stream)
    {
        // Some consumers can finish without pulling, but still require a valid stream.
        if (result.is<std::shared_ptr<Stream>>()
            && result.as<std::shared_ptr<Stream>>()->claimed())
        {
            result = stream_ownership_error();
        }
    }
    else if (exec.MaterializeInput(&Interpreter::OnEvalInput) == TransitionResult::Scheduled)
    {
        return;
    }
    exec.Next(&Interpreter::OnEvalInput);
}

void Interpreter::OnEvalInput(StepToken, Execution& exec)
{
    auto& result = exec.result();
    auto& frame = exec.frame();
    auto const kattr = frame.attributes();
    if (!(kattr & attr::accepts_error) && result.is<error>())
    {
        exec.Next(&Interpreter::OnReturn);
        return;
    }
    if (kattr & attr::is_hiord)
    {
        if ((kattr & attr::is_binary) && frame.expr.child(0).empty())
        {
            sol::object lhs, rhs;
            if (read_binary_operands(result, lhs, rhs, true)
                && lhs != sol::nil && rhs != sol::nil)
            {
                sol::object failure;
                Encoding operand(std::move(rhs), &failure);
                if (failure.valid() || operand.empty())
                {
                    result = failure.valid()
                        ? std::move(failure)
                        : lua::make_object(error("invalid operands", keyword_to_str(frame.opcode())));
                    exec.Next(&Interpreter::OnReturn);
                    return;
                }
                result = std::move(lhs);
                Encoding expression(frame.opcode(), {std::move(operand)});
                exec.Push(Frame(std::move(expression)), &Interpreter::OnReturn);
                return;
            }
        }
        exec.Next(SelectHiOrd(frame.opcode()));
        return;
    }

    auto const child = frame.expr.child(0);

    if (child.empty())
    {
        exec.Next(&Interpreter::OnExecute);
    }
    else
    {
        frame.value = std::exchange(
            result, lua::make_object(sol::nil)
        );

        exec.Push(Frame(child), &Interpreter::OnExecute);
    }
}

void Interpreter::OnReturnChild(StepToken, Execution& exec)
{
    if (exec.MaterializeInput(&Interpreter::OnReturnChild) == TransitionResult::Ready)
    {
        exec.Next(&Interpreter::OnReturn);
    }
}


void Interpreter::OnExecute(StepToken, Execution& exec)
{
    auto& result = exec.result();
    auto& frame = exec.frame();
    auto const child = frame.expr.child(0);
    // A child result is not an incoming argument, even for accepts_error keywords.
    if (!child.empty() && exec.ResumeValue(&Interpreter::OnExecute) == TransitionResult::Scheduled)
    {
        return;
    }
    exec.Next(&Interpreter::OnReturn);
    Keyword const k = frame.opcode();
    auto const kattr = frame.attributes();

    sol::object lhs = result;
    sol::object rhs = lua::make_object(haikan::null{});

    if (kattr & (attr::is_literal | attr::is_preproc))
    {
        // lhs = result;
        rhs = frame.expr.data();
    }
    else if (kattr & attr::is_binary)
    {
        if (!child.empty())
        {
            lhs = frame.value;
            rhs = result;
        }
        else
        {
            sol::object first, second;
            bool const extracted = read_binary_operands(result, first, second)
                && (k == Keyword::D || (first != sol::nil && second != sol::nil));
            if (extracted)
            {
                lhs = std::move(first);
                rhs = std::move(second);
            }
            else if (kattr & attr::is_operator)
            {
                result = lua::make_object(error("invalid operands", keyword_to_str(k)));
                return;
            }
        }
    }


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


void Interpreter::OnReturn(StepToken, Execution& exec)
{
    auto& result = exec.result();
    auto& frame = exec.frame();
    bool const boundary = exec.vm_.stack_.size() == 1;
    if (boundary && result.is<std::shared_ptr<Stream>>())
    {
        (void)exec.MaterializeInput(&Interpreter::OnReturn);
        return;
    }

    Keyword const k = frame.opcode();
    auto const kattr = frame.attributes();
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
    exec.Pop();
}

Interpreter::Frame& Interpreter::Execution::Push(Frame child, State const resume)
{
    auto& parent = frame();
    child.logging.log = parent.logging.log;
    child.logging.depth_offset = parent.logging.depth_offset;
    Next(resume);
    vm_.stack_.push_front(std::move(child));
    return frame();
}

TransitionResult Interpreter::Execution::ResumeValue(State const resume, State const fail)
{
    if (result().is<error>())
    {
        Next(fail);
        return TransitionResult::Scheduled;
    }
    // A lazy stream result can suspend the same handler again while it materializes.
    return MaterializeInput(resume);
}

TransitionResult Interpreter::Execution::MaterializeInput(State const continuation)
{
    if (!result().is<std::shared_ptr<Stream>>())
    {
        return TransitionResult::Ready;
    }

    auto cursor = result().as<std::shared_ptr<Stream>>()->claim();
    if (!cursor)
    {
        result() = stream_ownership_error();
        Next(continuation);
        return TransitionResult::Scheduled;
    }

    Frame boundary{EncodingView{}, &Interpreter::OnStreamPullSource};
    boundary.stream.consumer = std::move(cursor);
    boundary.value = lua::create_table(0, 0);
    Push(std::move(boundary), continuation);
    RequestElement<&Interpreter::OnStreamMaterializeValue, &Interpreter::OnStreamMaterializeEnd,
                   &Interpreter::OnStreamPopFrame>();
    return TransitionResult::Scheduled;
}

void Interpreter::OnStreamMaterializeValue(StepToken, Execution& exec)
{
    auto& frame = exec.frame();
    frame.value.as<sol::table>()[++frame.index] = exec.result();
    exec.Next(&Interpreter::OnStreamPullSource);
}

void Interpreter::OnStreamMaterializeEnd(StepToken, Execution& exec)
{
    exec.result() = std::move(exec.frame().value);
    exec.Pop();
}

void Interpreter::OnStreamPopFrame(StepToken, Execution& exec)
{
    exec.Pop();
}

void Interpreter::Step()
{
    Execution exec(*this);
    exec.frame().continuation({}, exec);
}

void Interpreter::OnStreamPullSource(StepToken, Execution& exec)
{
    auto& result = exec.result();
    auto& frame = exec.frame();
    auto& stream = frame.stream;
    auto pulled = stream.consumer->pull();
    if (!pulled)
    {
        exec.Next(stream.request->on_end);
        return;
    }

    if (*pulled == sol::nil)
    {
        result = lua::make_object(error("nil stream element", "Stream"));
        exec.Next(&Interpreter::OnStreamFail);
        return;
    }
    if (pulled->is<error>())
    {
        result = std::move(*pulled);
        exec.Next(&Interpreter::OnStreamFail);
        return;
    }

    stream.value = std::move(*pulled);
    stream.stage = 0;
    exec.Next(&Interpreter::OnStreamApplyStage);
}

void Interpreter::OnStreamApplyStage(StepToken, Execution& exec)
{
    auto& result = exec.result();
    auto& frame = exec.frame();
    auto& stream = frame.stream;
    auto const& stages = stream.consumer->stages();
    if (stream.stage == stages.size())
    {
        result = std::move(stream.value);
        exec.Next(stream.request->on_value);
        return;
    }

    auto const& stage = stages[stream.stage];
    result = stream.value;
    auto& child = exec.Push(Frame(EncodingView(*stage.expression)), &Interpreter::OnStreamResumeStage);
    if (stage.log.stack)
    {
        child.logging.log = stage.log;
    }
    child.logging.depth_offset = stage.depth;
}

void Interpreter::OnStreamResumeStage(StepToken, Execution& exec)
{
    auto& result = exec.result();
    if (exec.ResumeValue(&Interpreter::OnStreamResumeStage, &Interpreter::OnStreamFail) == TransitionResult::Scheduled)
    {
        return;
    }

    auto& frame = exec.frame();
    auto& stream = frame.stream;
    auto const& stage = stream.consumer->stages()[stream.stage];
    if (!stage.resume(stream.value, result))
    {
        exec.Next(result.is<error>()
            ? &Interpreter::OnStreamFail : &Interpreter::OnStreamPullSource);
        return;
    }
    if (stream.value == sol::nil)
    {
        result = lua::make_object(error("nil stream element", "Stream"));
        exec.Next(&Interpreter::OnStreamFail);
        return;
    }
    if (stage.trace)
    {
        stage.trace->values.push_back(stream.value);
    }
    ++stream.stage;
    exec.Next(&Interpreter::OnStreamApplyStage);
}

void Interpreter::OnStreamFail(StepToken, Execution& exec)
{
    auto& frame = exec.frame();
    frame.stream.consumer->cancel();
    exec.Next(frame.stream.request->on_error);
}


} // namespace impl
} // namespace haikan
