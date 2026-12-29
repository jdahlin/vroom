/*
 * base-initialization.cpp: [class.base.init] Initializing bases and
 * members: a constructor's ctor-initializer.
 */
#include "../template/unexpanded-packs.h"
#include "../expression/source-location.h"
#include "../basic/name-lookup.h"
#include "../declaration/declarations.h"
#include "../expression/constant-expression.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "classes.h"
#include "constructor-initializer.h"
#include "special-members.h"
#include "../../context/unexpanded.h"
#include "../basic/name-lookup.h"
#include "../template/implied-checks.h"

namespace cplusplus::sema2
{

static Checked delegation_ends(Context &context, Function constructor,
                               Class of);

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
Checked ConstructorInitializerRules::ctor_initializer(Function constructor,
                                                      CtorInitializer written,
                                                      Location at)
{
    Class of = *constructor.object_class();
    OwnedArray<Declaration> initialized;
    OwnedArray<Expression> initializers;
    if (written) {
        OwnedArray<syntax::MemInitializerParts> parts;
        syntax::mem_initializers(written, &parts);
        /* (each is analysed, after a failure too; which subobjects one
           that failed initializes is unknown, so the rest is not checked) */
        Failures failed;
        for (const syntax::MemInitializerParts &one : parts)
            failed.add(mem_initializer(of, one, initialized, initializers));
        if (failed)
            return failed.failed();
    }
    /* /9: "otherwise, the entity is default-initialized ([dcl.init])",
       which must be possible (a reference or a const member is not;
       [class.default.ctor]/2 asks the same of the implicit constructor) */
    bool delegates = false;
    for (Declaration d : initialized)
        delegates = delegates || d == Declaration(of);
    /* /6: "If a mem-initializer-id designates the constructor's class, it
       shall be the only mem-initializer" */
    if (delegates && initialized.size() != 1)
        return context.ill_formed(constructor.where(), "class.base.init",
                                  "an initializer for a delegating "
                                  "constructor must appear alone");
    SpecialMemberRules special(context);
    /* (the constructor it delegates to initializes them all; a template's
       own is judged at instantiation, [impl.clang]) */
    bool judged = !delegates && !of.is_pattern();
    Optional<UninitializedSubobject> missing;
    if (judged)
        missing = special.uninitialized_subobject(
            of,
            CheckedSpan<const Declaration>(initialized.data(),
                                           initialized.size()),
            false);
    if (missing)
        return special.must_initialize(at, of, *missing);
    if (judged)
        if (Checked used =
                InitializationRules(context).default_initialize_subobjects(
                    of,
                    CheckedSpan<const Declaration>(initialized.data(),
                                                   initialized.size()),
                    at, InitializationRules::SubobjectsOf::Written,
                    constructor);
            !used)
            return used;
    if (judged)
        if (Checked outlived = InitializationRules(context).subobjects_outlive(
                of,
                CheckedSpan<const Declaration>(initialized.data(),
                                               initialized.size()),
                CheckedSpan<const Expression>(initializers.data(),
                                              initializers.size()),
                constructor.where());
            !outlived)
            return outlived;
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
    (void)ConstantExpressionRules(context).check_invocations(constructor);
    constructor.set_member_initializers(
        context,
        CheckedSpan<const Declaration>(initialized.data(), initialized.size()),
        CheckedSpan<const Expression>(initializers.data(),
                                      initializers.size()));
    if (Checked bound =
            SourceLocationRules(context).bind_constructor(constructor, at);
        !bound)
        return bound;
    if (delegates)
        return delegation_ends(context, constructor, of);
    return done;
}

/* clang's message of a mem-initializer-id that names no subobject */
static Failed unknown_subobject(Context &context,
                                const syntax::MemInitializerParts &parts)
{
    return context.ill_formed(parts.id, "class.base.init",
                              "member initializer '{}' does not name a "
                              "non-static data member or base class",
                              context.name(parts.identifier));
}

/* [class.base.init]/2: "In a mem-initializer-id an initial unqualified
   identifier is looked up in the scope of the constructor's class and, if
   not found in that scope, in the scope containing the constructor's
   definition. ... Unless the mem-initializer-id names the constructor's
   class, a non-static data member of the constructor's class, or a direct
   or virtual base of that class, the mem-initializer is ill-formed."
   The subobject, a base class or data member (of a dependent base, a
   type alias made for it), or the class itself */
Analysed<Declaration> ConstructorInitializerRules::initialized_subobject(
    Class of, const syntax::MemInitializerParts &parts)
{
    Optional<Type> named;
    if (parts.identifier) {
        Name name = context.name(parts.identifier);
        auto found = context.lookup_in(of.members(), name).first();
        if (found && found->as_data_member())
            return *found;
        auto looked_up = NameLookup(context).unqualified(name, parts.id);
        if (!looked_up)
            return looked_up.failure();
        found = looked_up->first();
        if (found && found->as_type_alias())
            named = found->as_type_alias();
        else if (found && found->as_class())
            named = Type::of_class(*found);
        else if (found &&
                 found->as_template_parameter() == TemplateParameterKind::Type)
            named = context.template_parameter_type(
                *found->template_parameter_position());
        if (!named)
            return unknown_subobject(context, parts);
    } else {
        auto type = ClassRules(rules).base_class_type(
            syntax::base_specifier_parts(parts.id));
        if (!type)
            return type.failure();
        named = *type;
    }
    if (auto c = named->as_class(); c && initializable_class(of, *c)) {
        /* /4: "If a mem-initializer-id is ambiguous because it designates
           both a direct non-virtual base class and an inherited virtual base
           class, the mem-initializer is ill-formed." */
        bool direct = false;
        for (BaseClass edge : of.bases())
            direct = direct || (edge.base == *c && !edge.virtual_);
        if (direct && of.virtual_base(*c))
            return context.ill_formed(
                parts.id, "class.base.init",
                "base class initializer '{}' names both a direct base class "
                "and an inherited virtual base class",
                *named);
        return Declaration(*c);
    }
    for (uint32_t i = 0; i < of.dependent_base_count(); i++)
        if (of.dependent_base(i).type == context.unqualified(*named))
            return context.declare_type_alias(context.location(parts.id),
                                              Name(0), *named);
    /* (a virtual base of a dependent base, or none: judged in each
       specialization) */
    if (named->is_dependent())
        return context.declare_type_alias(context.location(parts.id), Name(0),
                                          *named);
    if (parts.identifier && !named->as_class())
        return unknown_subobject(context, parts);
    return context.ill_formed(parts.id, "class.base.init",
                              "type '{}' is not a direct or virtual base of "
                              "'{}'",
                              *named, Declaration(of));
}

/* whether two mem-initializers designate one subobject (the aliases of a
   dependent base are of one type) */
static bool same_subobject(Declaration a, Declaration b)
{
    auto x = a.as_type_alias();
    auto y = b.as_type_alias();
    if (x && y)
        return *x == *y;
    return a == b;
}

/* the member of the union `of` that `member` is, or is in by way of
   anonymous unions and structs; none when it is in no other such way */
static Optional<Declaration> variant_of(Class of, Declaration member)
{
    Optional<Declaration> at = member;
    while (at && at->as_data_member()) {
        Class in = *at->scope().owner()->as_class();
        if (in == of)
            return at;
        at = in.anonymous_object();
    }
    return none_value;
}

/* [class.base.init]/13: "An attempt to initialize more than one non-static
   data member of a union renders the program ill-formed.": the member
   `target` and one before it are of one union */
static bool exclusive_variants(const OwnedArray<Declaration> &initialized,
                               Declaration target)
{
    Optional<Declaration> at = target;
    while (at && at->as_data_member()) {
        Class in = *at->scope().owner()->as_class();
        if (in.key() == ClassKey::Union)
            for (Declaration earlier : initialized) {
                auto variant = variant_of(in, earlier);
                if (variant && !(*variant == *at))
                    return true;
            }
        at = in.anonymous_object();
    }
    return false;
}

bool ConstructorInitializerRules::initializable_class(Class of, Class named)
{
    bool initializable = named == of || of.virtual_base(named).has_value();
    for (BaseClass base : of.bases())
        initializable = initializable || base.base == named;
    return initializable;
}

Checked ConstructorInitializerRules::initialized_once(
    Context &context, Location at, Declaration target,
    const OwnedArray<Declaration> &initialized)
{
    for (Declaration earlier : initialized)
        if (same_subobject(earlier, target)) {
            if (target.as_data_member())
                return context.ill_formed(at, "class.base.init",
                                          "multiple initializations given "
                                          "for non-static member '{}'",
                                          target.name());
            return context.ill_formed(at, "class.base.init",
                                      "multiple initializations given for "
                                      "base '{}'",
                                      target);
        }
    if (exclusive_variants(initialized, target))
        return context.ill_formed(at, "class.base.init",
                                  "initializing multiple members of union");
    return done;
}

Checked ConstructorInitializerRules::mem_initializer(
    Class of, const syntax::MemInitializerParts &parts,
    OwnedArray<Declaration> &initialized, OwnedArray<Expression> &initializers)
{
    if (parts.other)
        return context.not_yet(parts.at, "class.base.init",
                               "this mem-initializer");
    auto target = initialized_subobject(of, parts);
    if (!target)
        return target.failure();
    /* /3: "If a mem-initializer-id is ambiguous because it designates
       both a direct non-virtual base class and an indirect virtual base
       class" (a class that is both is not analysed yet); /4: "A mem-initializer-list can
       initialize a base class using any class-or-decltype that denotes that
       base class type"; "the program is ill-formed if" one is initialized
       twice */
    if (Checked once = initialized_once(context, context.location(parts.id),
                                        *target, initialized);
        !once)
        return once;
    Type type = Type::fundamental(FundamentalType::Void);
    if (auto member = target->as_data_member())
        type = member->type();
    else if (auto alias = target->as_type_alias())
        type = *alias;
    else
        type = Type::of_class(*target->as_class());
    InitializerChecks checks(context);
    Restore<bool> initializing(context.within.in_mem_initializer, true);
    Optional<Location> data_member;
    if (target->as_data_member())
        data_member = target->where();
    Restore<Optional<Location>> member(context.within.member_initialized,
                                       data_member);
    auto value = subobject_initializer(type, parts, !target->as_data_member());
    if (!value)
        return value.failure();
    checks.keep(*value);
    if (!parts.expansion)
        if (Checked checked =
                expanded(context, *value, value->where(), "initializer");
            !checked)
            return checked.failure();
    /* [temp.variadic]/5.3: the bases of each element of the packs the
       mem-initializer names, made in each specialization */
    if (parts.expansion) {
        auto alias = target->as_type_alias();
        UnexpandedPacks named;
        if (alias) {
            unexpanded_packs(context, *alias, named);
            unexpanded_packs(context, *value, named);
        }
        if (named.empty())
            return context.ill_formed(parts.at, "temp.variadic",
                                      "pack expansion does not contain any "
                                      "unexpanded parameter packs");
        target = Declaration(
            context.declare_type_alias(context.location(parts.id), Name(0),
                                       context.pack_expansion(*alias)));
    }
    /* [ext:gnu_zero_length_array]: clang stores past the object */
    if (auto array = type.as_array(); array && !array->has_bound())
        if (auto made = value->type().as_array();
            made && made->has_bound() && made->bound())
            return context.not_yet(parts.at, "ext:gnu_zero_length_array",
                                   "a mem-initializer giving a flexible array "
                                   "member elements");
    initialized.append(*target);
    initializers.append(*value);
    return done;
}

/* [class.base.init]/6: "If a constructor delegates to itself directly or
   indirectly, the program is ill-formed, no diagnostic required" (clang
   reports it): the constructors `constructor` delegates to */
static Checked delegation_ends(Context &context, Function constructor, Class of)
{
    Optional<Function> next = constructor;
    /* (each is another constructor of the class, until one comes again) */
    for (uint32_t steps = 0; next; steps++) {
        auto delegated = next->member_initializer(of);
        if (!delegated || delegated->kind() != ExpressionKind::Construct)
            return done;
        next = delegated->called();
        if (*next == constructor)
            return context.ill_formed(constructor.where(), "class.base.init",
                                      "constructor for '{}' creates a "
                                      "delegation cycle",
                                      Declaration(of));
        if (steps == 1000)
            return done;
    }
    return done;
}

/* [class.base.init]/7: "The expression-list or braced-init-list in a
   mem-initializer is used to initialize the designated subobject (or, in
   the case of a delegating constructor, the complete class object)
   according to the initialization rules of [dcl.init] for
   direct-initialization." */
Analysed<Expression> ConstructorInitializerRules::subobject_initializer(
    Type type, const syntax::MemInitializerParts &parts, bool base)
{
    InitializedEntity::Kind kind = InitializedEntity::Kind::Variable;
    if (base)
        kind = InitializedEntity::Kind::Base;
    InitializationRules initialization(context,
                                       {.kind = kind, .written = parts.id});
    if (!parts.parenthesized)
        return initialization.list_initialize(type,
                                              BracedInitList(parts.braced));
    ScratchFrame<SyntaxElement> items(context.scratch);
    syntax::expression_list_items(parts.arguments, &items);
    ScratchFrame<Expression> arguments(context.scratch);
    if (Checked analysed =
            ExpressionRules(context).call_arguments(items, &arguments);
        !analysed)
        return analysed.failure();
    return initialization.direct_initialize(type, context.location(parts.at),
                                            arguments);
}

} // namespace cplusplus::sema2
