/*
 * unexpanded-packs.cpp: [temp.variadic]/7: the packs a construct names
 * and does not expand, reported or left to the lambda-expression's own
 * expansion.
 */
module;

#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_template;
import :model;

extern "C++" {

namespace cplusplus::sema2
{

/* whether `pack` is declared in the lambda-expression of `closure`: its
   parameters, or a declaration in its body */
static bool declared_in(Class closure, const UnexpandedPack &pack)
{
    if (pack.variable)
        return closure.members().encloses(pack.variable->scope());
    return pack.parameter->depth >=
           Declaration(closure).scope().template_levels();
}

/* `pack`, or what the member of `closure` it is captures: the pack
   declared outside (an init-capture's is its own) */
static UnexpandedPack captured(Closure closure, UnexpandedPack pack)
{
    if (!pack.variable)
        return pack;
    for (Optional<CaptureIndex> c = closure.first_capture(); c;
         c = closure.next_capture(*c)) {
        Capture capture = closure.capture(*c);
        if (!capture.kind.declared && capture.kind.entity &&
            Declaration(capture.member) == *pack.variable)
            return {.parameter = none_value, .variable = capture.kind.entity};
    }
    return pack;
}

/* the name of `pack`, looked up from the scope that named it (none: not
   declared around it any longer) */
static Optional<Name> name_of(const Context &context,
                              const UnexpandedPack &pack)
{
    if (pack.variable)
        return pack.variable->name();
    for (Optional<Scope> region = context.scope(); region;
         region = region->enclosing()) {
        if (!region->is_template_parameters())
            continue;
        for (Declaration d : *region)
            if (d.template_parameter_position() == *pack.parameter)
                return d.name();
    }
    return none_value;
}

bool names_packs_around(const Context &context, Class closure, uint32_t since)
{
    for (uint32_t i = since; i < context.closure_pack_count(); i++) {
        ClosurePack named = context.named_pack(i);
        if (!declared_in(closure, {.parameter = named.parameter,
                                   .variable = named.variable}))
            return true;
    }
    return false;
}

void left_to_expansion(Context &context, Closure closure, Expression captured)
{
    if (!context.pack_named)
        return;
    UnexpandedPacks packs;
    unexpanded_packs(context, captured, packs);
    for (UnexpandedPack pack : packs)
        context.closure_names_pack(
            closure, {.parameter = pack.parameter, .variable = pack.variable});
}

Checked unexpanded_in(Context &context, const UnexpandedPacks &packs,
                      Location at, const char *what)
{
    ScratchFrame<Name> names(context.scratch);
    Optional<Class> closure = context.lambda_around();
    bool deferred = false;
    for (UnexpandedPack pack : packs) {
        if (closure)
            pack = captured(*closure->closure(), pack);
        if (closure && !declared_in(*closure, pack)) {
            deferred = true;
            continue;
        }
        auto name = name_of(context, pack);
        bool listed = !name;
        for (Name other : names)
            listed = listed || other == *name;
        if (!listed)
            names.append(*name);
    }
    if (deferred && names.empty()) {
        for (UnexpandedPack pack : packs) {
            pack = captured(*closure->closure(), pack);
            context.closure_names_pack(
                *closure->closure(),
                {.parameter = pack.parameter, .variable = pack.variable});
        }
        return done;
    }
    context.unexpanded_in_lambda = static_cast<bool>(closure);
    if (names.empty())
        return context.ill_formed(at, "temp.variadic",
                                  "{} contains an unexpanded parameter pack",
                                  what);
    if (names.size() == 1)
        return context.ill_formed(at, "temp.variadic",
                                  "{} contains unexpanded parameter pack "
                                  "'{}'",
                                  what, names[0]);
    if (names.size() == 2)
        return context.ill_formed(at, "temp.variadic",
                                  "{} contains unexpanded parameter packs "
                                  "'{}' and '{}'",
                                  what, names[0], names[1]);
    return context.ill_formed(at, "temp.variadic",
                              "{} contains unexpanded parameter packs '{}', "
                              "'{}', ...",
                              what, names[0], names[1]);
}

/* `type` in a type that names a pack of `packs` too, which decides how many
   there are: `type` alone names none (te<0, tuple<T...>>::type, beside T).
   None: of a template template-parameter's alone */
Optional<Type> ExpansionChecks::repeated(SyntaxElement at, Type type,
                                         const UnexpandedPacks &packs)
{
    Optional<Type> pack;
    for (const UnexpandedPack &one : packs) {
        if (one.variable) {
            auto variable = one.variable->as_variable();
            if (variable)
                pack = *variable->type().as_pack_expansion();
        } else if (one.value) {
            pack = context.dependent_decltype(*one.value);
        } else {
            pack = one.type;
        }
        if (pack)
            break;
    }
    if (!pack)
        return none_value;
    const std::array types{type, *pack};
    return context.dependent_decltype(new (context) TypeTraitExpression(
        at, Type::fundamental(FundamentalType::Bool), 0, TypeTraitKind::IsSame,
        {types.data(), types.size()}));
}

void ExpansionChecks::each(SyntaxElement at, OwnedArray<Context::Obliged> &list,
                           uint32_t first, const UnexpandedPacks &packs)
{
    for (uint32_t i = first; i < list.size(); i++) {
        Context::Obliged one = list[i];
        /* (of an expansion inside the pattern) */
        if (one.expanded)
            continue;
        if (!has_unexpanded_pack(context, one.type)) {
            auto each = repeated(at, one.type, packs);
            if (!each)
                continue;
            one.type = *each;
        }
        one.expanded = true;
        list[i] = one;
    }
}

} // namespace cplusplus::sema2

} // extern "C++"
