/**
 * @file
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include "haikan/impl/type_registry.hpp"
#include "haikan/impl/lua_state.hpp"

namespace haikan {
namespace impl {

sol::object type_codec<haikan::null, void>::serialize(haikan::null, sol::state_view state)
{
    auto* const L = state.lua_state();
    lua::push_null(L);
    auto result = sol::stack::get<sol::object>(L, -1);
    lua_pop(L, 1);
    return result;
}

void TypeRegistry::init_builtin_types(sol::state_view state)
{
    if (get_rmeta(state, type<haikan::null>) && get_rmeta(state, type<error>))
    {
        return;
    }

    ReflectionContextFactory factory(state);
    TypeRegistrar<error>::initialize_struct(factory);
    auto context = TypeRegistrar<haikan::null>::initialize_struct(factory);
    context.usertype_set(sol::meta_function::equal_to, [](sol::object lhs, sol::object rhs) {
        return lhs.is<haikan::null>() && rhs.is<haikan::null>();
    });
    context.usertype_set(sol::meta_function::to_string, [](haikan::null const&) {
        return "null";
    });
    auto& meta = context.reflection_meta();
    meta.serialize = [](sol::object value) { return value; };
    meta.deserialize = [](sol::object value) {
        return value.is<haikan::null>() ? value : sol::make_object(value.lua_state(), sol::nil);
    };

    for (auto& record : factory.records)
    {
        record.on_init(state);
    }
}

} // namespace impl
} // namespace haikan
