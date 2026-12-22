/*
 * base-initialization.cpp: [class.base.init] Initializing bases and
 * members: a constructor's ctor-initializer.
 */
#include "../declaration/declarations.h"
#include "../expression/constant-expression.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "special-members.h"

namespace cplusplus::sema2
{

/*
 * [class.base.init]/1:
 *
 *     ctor-initializer:
 *         ':' mem-initializer-list
 *
 * each mem-initializer's subobject and initializer, kept with the
 * constructor; /9: a base class or a member it does not designate is
 * default-initialized (a member with a default member initializer
 * initialized by it), which must be possible
 */
Checked DeclarationRules::ctor_initializer(Function constructor,
                                           CtorInitializer written)
{
    Class of = *constructor.object_class();
    OwnedArray<Declaration> initialized;
    OwnedArray<Expression> initializers;
    if (written) {
        OwnedArray<syntax::MemInitializerParts> parts;
        syntax::mem_initializers(written, &parts);
        for (const syntax::MemInitializerParts &one : parts)
            if (Checked checked =
                    mem_initializer(of, one, initialized, initializers);
                !checked)
                return checked;
    }
    /* /9: "otherwise, the entity is default-initialized ([dcl.init])",
       which must be possible (a reference or a const member is not;
       [class.default.ctor]/2 asks the same of the implicit constructor) */
    SpecialMemberRules special(context);
    if (auto missing = special.uninitialized_subobject(
            of,
            CheckedSpan<const Declaration>(initialized.data(),
                                           initialized.size()),
            false))
        return special.must_initialize(constructor, of, *missing);
    /* (the members left to their default member initializers) */
    if (!context.pending_invocations.empty())
        for (Declaration d : of.members()) {
            auto member = d.as_data_member();
            bool named = false;
            for (Declaration e : initialized)
                named = named || e == d;
            if (!member || named)
                continue;
            if (Checked used =
                    ConstantExpressionRules(context).default_initialized(
                        *member, constructor);
                !used)
                return used;
        }
    constructor.set_member_initializers(
        context,
        CheckedSpan<const Declaration>(initialized.data(), initialized.size()),
        CheckedSpan<const Expression>(initializers.data(),
                                      initializers.size()));
    return done;
}

/* [class.base.init]/2: "In a mem-initializer-id an initial unqualified
   identifier is looked up in the scope of the constructor's class and, if
   not found in that scope, in the scope containing the constructor's
   definition. ... Unless the mem-initializer-id names the constructor's
   class, a non-static data member of the constructor's class, or a direct
   or virtual base of that class, the mem-initializer is ill-formed." */
Checked DeclarationRules::mem_initializer(
    Class of, const syntax::MemInitializerParts &parts,
    OwnedArray<Declaration> &initialized, OwnedArray<Expression> &initializers)
{
    if (parts.other)
        return context.not_yet(parts.at, "class.base.init",
                               "this mem-initializer");
    Name name = context.name(parts.identifier);
    Optional<Declaration> target;
    Optional<Declaration> found = context.lookup_in(of.members(), name).first();
    if (found && found->as_data_member())
        target = found;
    for (BaseClass base : of.bases())
        if (!target && Declaration(base.base).name() == name)
            target = Declaration(base.base);
    if (!target && Declaration(of).name() == name)
        return context.not_yet(parts.at, "class.base.init",
                               "a delegating constructor");
    if (!target)
        return context.ill_formed(parts.identifier, "class.base.init",
                                  "member initializer '{}' does not name a "
                                  "non-static data member or base class",
                                  name);
    /* /3: "If a mem-initializer-id is ambiguous because it designates
       both a direct non-virtual base class and an indirect virtual base
       class" (no virtual base yet); /4: "A mem-initializer-list can
       initialize a base class using any class-or-decltype that denotes that
       base class type"; "the program is ill-formed if" one is initialized
       twice */
    for (Declaration earlier : initialized)
        if (earlier == *target) {
            if (target->as_data_member())
                return context.ill_formed(parts.identifier, "class.base.init",
                                          "multiple initializations given "
                                          "for non-static member '{}'",
                                          name);
            return context.ill_formed(parts.identifier, "class.base.init",
                                      "multiple initializations given for "
                                      "base '{}'",
                                      *target);
        }
    Type type = Type::fundamental(FundamentalType::Void);
    if (auto member = target->as_data_member())
        type = member->type();
    else
        type = Type::of_class(*target->as_class());
    if (auto member = target->as_data_member(); member && member->bit_width())
        return context.not_yet(parts.at, "class.base.init",
                               "a bit-field's mem-initializer");
    auto value = subobject_initializer(type, parts, !target->as_data_member());
    if (!value)
        return value.failure();
    initialized.append(*target);
    initializers.append(*value);
    return done;
}

/* [class.base.init]/7: "The expression-list or braced-init-list in a
   mem-initializer is used to initialize the designated subobject (or, in
   the case of a delegating constructor, the complete class object)
   according to the initialization rules of [dcl.init] for
   direct-initialization." */
Analysed<Expression> DeclarationRules::subobject_initializer(
    Type type, const syntax::MemInitializerParts &parts, bool base)
{
    if (!parts.parenthesized)
        return context.not_yet(parts.braced, "class.base.init",
                               "a braced-init-list mem-initializer");
    InitializedEntity::Kind kind = InitializedEntity::Kind::Variable;
    if (base)
        kind = InitializedEntity::Kind::Base;
    InitializationRules initialization(
        context, {.kind = kind, .written = parts.identifier});
    ScratchFrame<SyntaxElement> items(context.scratch);
    syntax::expression_list_items(parts.arguments, &items);
    /* [temp.dep.expr]: a subobject of a dependent type, initialized at
       instantiation */
    if (type.is_dependent()) {
        ScratchFrame<Expression> arguments(context.scratch);
        if (Checked analysed =
                ExpressionRules(context).call_arguments(items, &arguments);
            !analysed)
            return analysed.failure();
        return ExpressionRules(context).made_dependent(
            context.location(parts.at), DependentForm::Construct, 0,
            arguments.span(), type);
    }
    if (auto c = type.as_class()) {
        ScratchFrame<Expression> arguments(context.scratch);
        if (Checked analysed =
                ExpressionRules(context).call_arguments(items, &arguments);
            !analysed)
            return analysed.failure();
        return initialization.construct(parts.identifier, *c, arguments);
    }
    /* /8 of a scalar: "if the expression-list of the mem-initializer is
       omitted, the entity is value-initialized" */
    if (items.empty())
        return initialization.value_initialize(type,
                                               context.location(parts.at));
    if (items.size() != 1)
        return context.ill_formed(items[1], "dcl.init",
                                  "excess elements in scalar initializer");
    ExpressionRules expressions(context);
    auto value = expressions.expression(items[0]);
    if (!value)
        return value.failure();
    return initialization.copy_initialize(type, *value);
}

} // namespace cplusplus::sema2
