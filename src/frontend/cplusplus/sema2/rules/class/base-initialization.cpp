/*
 * base-initialization.cpp: [class.base.init] Initializing bases and
 * members: a constructor's ctor-initializer.
 */
#include "../basic/name-lookup.h"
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
    /* /6: "If a mem-initializer-id designates the constructor's class, it
       shall be the only mem-initializer; the constructor is a delegating
       constructor" (nothing else is initialized) */
    bool delegating = false;
    for (uint32_t i = 0; i < initialized.size(); i++)
        delegating =
            delegating || (initialized[i] == Declaration(of) &&
                           initializers[i].type() == Type::of_class(of));
    if (delegating && initialized.size() > 1)
        return context.ill_formed(written, "class.base.init",
                                  "an initializer for a delegating "
                                  "constructor must appear alone");
    if (delegating) {
        constructor.set_member_initializers(
            context,
            CheckedSpan<const Declaration>(initialized.data(),
                                           initialized.size()),
            CheckedSpan<const Expression>(initializers.data(),
                                          initializers.size()));
        return done;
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
        return special.must_initialize(
            definition_at.value_or(constructor.where()), of, *missing);
    if (Checked used =
            InitializationRules(context).default_initialize_subobjects(
                of,
                CheckedSpan<const Declaration>(initialized.data(),
                                               initialized.size()),
                constructor.where());
        !used)
        return used;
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
   or virtual base of that class, the mem-initializer is ill-formed."  The
   type a mem-initializer-id that is no member's names */
Analysed<Type> DeclarationRules::mem_initializer_class(
    Class of, const syntax::MemInitializerParts &parts)
{
    /* [temp.param]: a constructor template's own parameter */
    if (parts.identifier) {
        auto parameter = NameLookup(context).unqualified(
            context.name(parts.identifier), parts.identifier);
        if (!parameter)
            return parameter.failure();
        if (!parameter->empty() && parameter->first()->as_template_parameter())
            return base_class_type(
                {.at = parts.at, .identifier = parts.identifier});
    }
    /* (the constructor's parameters are not in that scope) */
    EnteredScope region(context, of.members());
    if (parts.identifier) {
        Name name = context.name(parts.identifier);
        if (Declaration(of).name() == name)
            return Type::of_class(of);
        for (BaseClass base : of.bases())
            if (Declaration(base.base).name() == name)
                return Type::of_class(base.base);
        for (BaseClass base : of.virtual_bases())
            if (Declaration(base.base).name() == name)
                return Type::of_class(base.base);
        auto looked_up =
            NameLookup(context).unqualified(name, parts.identifier);
        if (!looked_up)
            return looked_up.failure();
        auto found = looked_up->first();
        if (found && found->as_type_alias())
            return *found->as_type_alias();
        if (found && !found->as_class() && !found->as_template_parameter())
            return Type::fundamental(FundamentalType::Void);
        if (!found)
            return Type::fundamental(FundamentalType::Void);
        return base_class_type(
            {.at = parts.at, .identifier = parts.identifier});
    }
    syntax::BaseSpecifierParts named =
        syntax::base_specifier_parts(parts.class_or_decltype);
    if (named.other || (!named.identifier && !named.template_id))
        return context.not_yet(parts.at, "class.base.init",
                               "this mem-initializer");
    return base_class_type(named);
}

/* the subobject the mem-initializer designates: a data member, a base
   class, or `of` itself: of a delegating constructor, or in a template of
   a base of a dependent type, which the initializer's type then is */
Checked DeclarationRules::mem_initializer(
    Class of, const syntax::MemInitializerParts &parts,
    OwnedArray<Declaration> &initialized, OwnedArray<Expression> &initializers)
{
    if (parts.other)
        return context.not_yet(parts.at, "class.base.init",
                               "this mem-initializer");
    SyntaxElement at = parts.identifier;
    if (!at)
        at = parts.class_or_decltype;
    Optional<Declaration> target;
    if (parts.identifier) {
        Optional<Declaration> found =
            context.lookup_in(of.members(), context.name(parts.identifier))
                .first();
        if (found && found->as_data_member())
            target = found;
    }
    Type type = Type::fundamental(FundamentalType::Void);
    if (target) {
        type = target->as_data_member()->type();
    } else {
        auto named = mem_initializer_class(of, parts);
        if (!named)
            return named.failure();
        type = named->unqualified();
        auto class_ = type.as_class();
        bool base = class_ && of.virtual_base(*class_);
        if (class_)
            for (BaseClass direct : of.bases())
                base = base || Declaration(direct.base) == Declaration(*class_);
        for (uint32_t i = 0; i < of.dependent_base_count(); i++)
            base = base || of.dependent_base(i).type == type;
        bool delegating = class_ && Declaration(*class_) == Declaration(of);
        if (class_ && base)
            target = Declaration(*class_);
        else if (base || delegating || type.is_dependent())
            target = Declaration(of);
    }
    if (!target && parts.identifier)
        return context.ill_formed(at, "class.base.init",
                                  "member initializer '{}' does not name a "
                                  "non-static data member or base class",
                                  context.name(parts.identifier));
    if (!target)
        return context.ill_formed(at, "class.base.init",
                                  "type '{}' is not a direct or virtual base "
                                  "of '{}'",
                                  type, Declaration(of));
    /* /3: "If a mem-initializer-id is ambiguous because it designates
       both a direct non-virtual base class and an indirect virtual base
       class" (a class that is both is not analysed yet); /4: "A mem-initializer-list can
       initialize a base class using any class-or-decltype that denotes that
       base class type"; "the program is ill-formed if" one is initialized
       twice */
    bool whole = *target == Declaration(of);
    for (Declaration earlier : initialized)
        if (earlier == *target && !whole) {
            if (target->as_data_member())
                return context.ill_formed(at, "class.base.init",
                                          "multiple initializations given "
                                          "for non-static member '{}'",
                                          target->name());
            return context.ill_formed(at, "class.base.init",
                                      "multiple initializations given for "
                                      "base '{}'",
                                      *target);
        }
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
    InitializedEntity::Kind kind = InitializedEntity::Kind::Variable;
    if (base)
        kind = InitializedEntity::Kind::Base;
    SyntaxElement at = parts.identifier;
    if (!at)
        at = parts.class_or_decltype;
    InitializationRules initialization(context, {.kind = kind, .written = at});
    if (!parts.parenthesized) {
        if (type.is_dependent())
            return context.not_yet(parts.braced, "class.base.init",
                                   "a braced-init-list mem-initializer of a "
                                   "dependent type");
        return initialization.list_initialize(type,
                                              BracedInitList(parts.braced));
    }
    ScratchFrame<SyntaxElement> items(context.scratch);
    syntax::expression_list_items(parts.arguments, &items);
    /* [temp.dep.expr]: a subobject of a dependent type, or of class type
       and dependent arguments, initialized at instantiation */
    ScratchFrame<Expression> arguments(context.scratch);
    bool dependent = type.is_dependent();
    if (dependent || type.as_class())
        if (Checked analysed =
                ExpressionRules(context).call_arguments(items, &arguments);
            !analysed)
            return analysed.failure();
    for (Expression argument : arguments)
        dependent = dependent || argument.type().is_dependent();
    if (dependent) {
        DependentConstruct form = DependentConstruct::Parenthesized;
        if (base)
            form = DependentConstruct::Subobject;
        return ExpressionRules(context).made_dependent(
            context.location(parts.at), DependentForm::Construct,
            static_cast<uint8_t>(form), arguments.span(), type);
    }
    if (auto c = type.as_class())
        return initialization.construct(at, *c, arguments);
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
