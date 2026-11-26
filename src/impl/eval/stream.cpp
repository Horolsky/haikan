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

template <> void Interpreter::Evaluate<Keyword::Arange>(Interpreter::Stack& stack)
{
    auto& frame = stack.front();
    register_ = make_arange_stream(register_);
    frame.continuation = &Interpreter::OnReturn;
}

template <> void Interpreter::Evaluate<Keyword::First>(Interpreter::Stack& stack)
{
    auto& frame = stack.front();
    if (!frame.stream.consumer)
    {
        frame.stream.consumer = Stream::make_and_claim(register_);
    }

    if (!frame.stream.consumer)
    {
        register_ = lua::make_object(haikan::null{});
        frame.continuation = &Interpreter::OnReturn;
        return;
    }

    PullStatus const status = Pull(frame);
    if (status == PullStatus::Pending)
    {
        return;
    }
    if (status == PullStatus::End)
    {
        register_ = lua::make_object(haikan::null{});
    }
    if (status != PullStatus::Error)
    {
        frame.stream.consumer->cancel();
    }
    frame.continuation = &Interpreter::OnReturn;
}

template <> void Interpreter::Evaluate<Keyword::ToList>(Interpreter::Stack& stack)
{
    auto& frame = stack.front();
    if (register_.is<error>())
    {
        frame.continuation = &Interpreter::OnReturn;
        return;
    }
    if (register_.get_type() == sol::type::table && !frame.stream.consumer)
    {
        frame.continuation = &Interpreter::OnReturn;
        return;
    }

    if (!frame.stream.consumer && !register_.is<std::shared_ptr<Stream>>())
    {
        sol::table output = lua::create_table(1, 0);
        output[1] = register_ == sol::nil ? lua::make_object(haikan::null{}) : register_;
        register_ = output;
        frame.continuation = &Interpreter::OnReturn;
        return;
    }

    if (!frame.stream.consumer)
    {
        frame.stream.consumer = register_.as<std::shared_ptr<Stream>>()->claim();
        frame.value = lua::create_table(0, 0);
        frame.internal_state_index = 0;
    }
    frame.continuation = &Interpreter::OnMaterialize;
}

} // namespace impl
} // namespace haikan
