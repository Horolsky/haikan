#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"

#include "haikan/error.hpp"
#include "haikan/null.hpp"
#include "haikan/impl/lua_state.hpp"
#include "haikan/impl/stream.hpp"

namespace haikan {
namespace impl {

namespace
{

class ArangeSource final : public StreamSource
{
public:
    ArangeSource(lua_Integer start, lua_Integer stop, lua_Integer step)
        : current_{start}, stop_{stop}, step_{step}
    {
    }

    boost::optional<sol::object> pull() override
    {
        if (cancelled_ || done_ || step_ == 0
            || (step_ > 0 ? current_ >= stop_ : current_ <= stop_))
        {
            return boost::none;
        }
        lua_Integer const value = current_;
        lua_Integer const maximum = std::numeric_limits<lua_Integer>::max();
        lua_Integer const minimum = std::numeric_limits<lua_Integer>::min();
        if ((step_ > 0 && current_ > maximum - step_)
            || (step_ < 0 && current_ < minimum - step_))
        {
            done_ = true;
        }
        else
        {
            current_ += step_;
        }
        return {lua::make_object(value)};
    }

    void cancel() noexcept override { cancelled_ = true; }

private:
    lua_Integer current_;
    lua_Integer stop_;
    lua_Integer step_;
    bool cancelled_{false};
    bool done_{false};
};


sol::object make_arange_stream(sol::object const& value)
{
    lua_Integer start = 0;
    lua_Integer stop = 0;
    lua_Integer step = 1;

    if (value.is<lua_Integer>())
    {
        stop = value.as<lua_Integer>();
    }
    else if (value.get_type() == sol::type::table)
    {
        sol::table const args = value.as<sol::table>();
        sol::object const first = args[1];
        sol::object const second = args[2];
        sol::object const third = args[3];
        if (args.size() == 2 && first.is<lua_Integer>() && second.is<lua_Integer>())
        {
            start = first.as<lua_Integer>();
            stop = second.as<lua_Integer>();
        }
        else if (args.size() == 3 && first.is<lua_Integer>()
                 && second.is<lua_Integer>() && third.is<lua_Integer>())
        {
            start = first.as<lua_Integer>();
            stop = second.as<lua_Integer>();
            step = third.as<lua_Integer>();
        }
        else
        {
            return lua::make_object(error("invalid operands", "Arange"));
        }
    }
    else
    {
        return lua::make_object(error("invalid operands", "Arange"));
    }

    if (step == 0)
    {
        return lua::make_object(error("step cannot be zero", "Arange"));
    }
    return lua::make_object(Stream::make(std::make_unique<ArangeSource>(start, stop, step)));
}

} // namespace

namespace eval {

namespace {

void OnStreamFirstValue(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    frame.stream.consumer->cancel();
    exec.Next(&Interpreter::OnReturn);
}

void OnStreamFirstEnd(Interpreter::StepToken, Interpreter::Execution& exec)
{
    exec.result() = lua::make_object(haikan::null{});
    exec.Next(&Interpreter::OnReturn);
}

} // namespace

template <> void OnEvaluate<Keyword::Arange>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    exec.result() = make_arange_stream(exec.result());
    exec.Next(&Interpreter::OnReturn);
}

template <> void OnEvaluate<Keyword::First>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    frame.stream.consumer = Stream::make_and_claim(exec.result());
    if (!frame.stream.consumer)
    {
        exec.Next(&OnStreamFirstEnd);
        return;
    }
    exec.RequestElement<&OnStreamFirstValue, &OnStreamFirstEnd>();
}

template <> void OnEvaluate<Keyword::ToList>(Interpreter::StepToken, Interpreter::Execution& exec)
{
    if (exec.MaterializeInput(&Interpreter::OnReturn) == TransitionResult::Scheduled)
    {
        return;
    }

    if (exec.result().get_type() != sol::type::table)
    {
        sol::table output = lua::create_table(1, 0);
        output[1] = exec.result() == sol::nil ? lua::make_object(haikan::null{}) : exec.result();
        exec.result() = output;
    }
    exec.Next(&Interpreter::OnReturn);
}

} // namespace eval

} // namespace impl
} // namespace haikan
