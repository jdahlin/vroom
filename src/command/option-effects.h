/*
 * option-effects.h: what most rows of an option table do.
 *
 * Purpose: a row that only stores something needs no function of its own: it
 * names the member it stores to.  They work for every front end's State.
 * Boundary: storing, and refusing a value that is none.  A row that has to
 * know more has a function beside its table.
 * In all: `Group` is a member of the State, or a function of it that gives a
 * reference to where the group is; `Field` is a member of that group.  Or
 * `Field` alone is a member of the State.
 */
#ifndef VCC_COMMAND_OPTION_EFFECTS_H
#define VCC_COMMAND_OPTION_EFFECTS_H

#include <optional>
#include <type_traits>

#include "option-table.h"
#include "text.h"

namespace command
{

template <class> struct MemberClass;
template <class C, class T> struct MemberClass<T C::*> {
    using Class = C;
};
/* the State whose member `Member` points to */
template <auto Member>
using StateOf = typename MemberClass<decltype(Member)>::Class;

template <auto Group> auto &group_of(StateOf<Group> &reading)
{
    if constexpr (std::is_member_function_pointer_v<decltype(Group)>)
        return (reading.*Group)();
    else
        return reading.*Group;
}

/* the member `Field` of the group `Group` is whether the option is on */
template <auto Group, auto Field>
void toggle(StateOf<Group> &reading, const Argument &argument)
{
    group_of<Group>(reading).*Field = argument.on;
}
/* ... or whether it is off (-fomit-frame-pointer: no frame pointer) */
template <auto Group, auto Field>
void toggle_opposite(StateOf<Group> &reading, const Argument &argument)
{
    group_of<Group>(reading).*Field = !argument.on;
}
template <auto Group, auto Field, auto Value>
void set(StateOf<Group> &reading, const Argument & /*argument*/)
{
    group_of<Group>(reading).*Field = Value;
}
template <auto Field, auto Value>
void set(StateOf<Field> &reading, const Argument & /*argument*/)
{
    reading.*Field = Value;
}
template <auto Group, auto Field>
void text(StateOf<Group> &reading, const Argument &argument)
{
    group_of<Group>(reading).*Field = argument.value;
}
template <auto Field>
void text(StateOf<Field> &reading, const Argument &argument)
{
    reading.*Field = argument.value;
}
template <auto Field>
void append(StateOf<Field> &reading, const Argument &argument)
{
    (reading.*Field).push_back(argument.value);
}

/* the member `Field` of the State is whether the option is on */
template <auto Field>
void toggle(StateOf<Field> &reading, const Argument &argument)
{
    reading.*Field = argument.on;
}

/* ---- rows whose value is checked ---- */

/* what an optional holds; any other type itself */
template <class T> struct Held {
    using Type = T;
};
template <class T> struct Held<std::optional<T>> {
    using Type = T;
};

/* the value is a number */
template <auto Group, auto Field>
void number(StateOf<Group> &reading, const Argument &argument)
{
    auto &field = group_of<Group>(reading).*Field;
    typename Held<std::remove_reference_t<decltype(field)>>::Type value = 0;
    if (number_parse(argument.value, value))
        field = value;
    else
        reading.value_refuse(argument);
}

/* the value is one of `Names` */
template <auto Group, auto Field, const auto &Names>
void choice(StateOf<Group> &reading, const Argument &argument)
{
    const auto *value = value_find(Names, argument.value);
    if (!value) {
        if (argument.value.empty()) /* the row allows it: not said */
            return;
        reading.value_refuse(argument);
        return;
    }
    group_of<Group>(reading).*Field = *value;
}

/* the row of an option whose value is one of `Names` */
template <auto Group, auto Field, const auto &Names>
consteval Option<StateOf<Group>> one_of(std::string_view name,
                                        std::string_view value = {},
                                        std::string_view help = {})
{
    return {.name = name,
            .form = Form::Equals,
            .apply = choice<Group, Field, Names>,
            .value = value,
            .help = help,
            .choices = {.names = names_of<Names>.data(),
                        .count = names_of<Names>.size()}};
}

} // namespace command
#endif
