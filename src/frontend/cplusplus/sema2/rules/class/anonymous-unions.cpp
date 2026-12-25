/*
 * anonymous-unions.cpp: [class.union.anon] Anonymous unions, and clang's
 * anonymous structs ([impl.clang]).
 */
#include "../declaration/declarations.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

static Checked anonymous_member(Context &context, Declaration member,
                                const char *what);

/*
 * [class.union.anon]/1:
 *
 *     union { member-specification } ;
 *
 * "is called an anonymous union; it defines an unnamed type and an unnamed
 * object of that type called an anonymous union object."
 */
Checked DeclarationRules::anonymous_object(Type type,
                                           const DeclSpecifiers &specifiers)
{
    SyntaxElement at = specifiers.anonymous;
    Type plain = type;
    if (type.as_atomic())
        plain = type.atomic_value();
    Class c = *plain.as_class();
    const char *what = "struct";
    bool union_ = c.key() == ClassKey::Union;
    if (union_)
        what = "union";
    /* [ext:clang_atomic]: ignored */
    if (type.as_atomic())
        context.warning(context.location(at), "ignored-qualifiers",
                        "anonymous {} cannot be '_Atomic'", what);
    if (!attributes(context, specifiers.attributes,
                    AttributeSubject::Declared) ||
        !no_effects(context, specifiers.effects))
        return Failed{Failure::Unsupported};
    if (specifiers.inline_)
        return context.ill_formed(specifiers.inline_, "dcl.inline",
                                  "'inline' can only appear on functions and "
                                  "non-local variables");
    if (specifiers.constexpr_.kind != ConstexprKind::None)
        return context.ill_formed(specifiers.constexpr_.at, "dcl.constexpr",
                                  "{} cannot be marked constexpr", what);
    if (specifiers.virtual_)
        return context.ill_formed(specifiers.virtual_, "dcl.fct.spec",
                                  "'virtual' can only appear on non-static "
                                  "member functions");
    /* (a typedef that names nothing: clang's warning) */
    if (specifiers.typedef_ || specifiers.constinit_ || specifiers.thread_ ||
        specifiers.explicit_)
        return context.not_yet(at, "class.union.anon",
                               "an unnamed class declared with these "
                               "specifiers");
    auto owner = context.scope().owner();
    bool member = owner && owner->as_class();
    if (!member && !union_)
        return context.ill_formed(at, "class.union.anon",
                                  "anonymous structs and classes must be "
                                  "class members");
    if (!c.bases().empty() || c.dependent_base_count())
        return context.not_yet(at, "class.union.anon",
                               "an anonymous struct with a base class");
    /* (a refused member's name is refused here too, the others bound) */
    if (c.has_lost_members())
        context.names_lost_in(c.members());
    /* (each member's errors are its own, and the others are bound) */
    Failures failed;
    for (Declaration d : c.members())
        failed.add(anonymous_member(context, d, what));
    if (c.has_lost_members())
        failed.add(context.refused_quietly(context.last_refusal()));
    /* [dcl.pre]/5: "the decl-specifier-seq shall introduce one or more names
       into the program" (a member that failed would have) */
    if (!failed && !context.member_was_refused(c) && !c.members().last())
        context.extension_warning(context.location(at), "missing-declarations",
                                  "declaration does not declare anything");
    if (!member) {
        failed.add(anonymous_variable(c, type, specifiers));
        if (failed)
            return failed.failed();
        return done;
    }
    /* /2: "A storage class is not allowed in a declaration of an anonymous
       union in a class scope." */
    StorageClass storage = specifiers.storage.kind;
    if (storage != StorageClass::None && union_)
        return context.ill_formed(specifiers.storage.at, "class.union.anon",
                                  "anonymous union at class scope must not "
                                  "have a storage specifier");
    /* ([impl.clang]: an anonymous struct's storage class says nothing, and
       its cv-qualifiers are dropped, with a warning) */
    DataMember object = context.declare_data_member(
        context.location(at), Name(0), type.unqualified(), false);
    c.become_anonymous(context, object);
    failed.add(bind_anonymous(c, what));
    /* (bound, its errors aside: no layout for the class of an ill-formed
       member) */
    if (failed) {
        context.member_refused(*owner->as_class());
        return failed.failed();
    }
    /* [class.union.anon]/4: "At most one variant member of a union may have a
       default member initializer." (clang's words are the enclosing union's) */
    if (object.has_variant_initializer())
        context.mark_member_initialized(*owner->as_class());
    return done;
}

/* [class.union]/1: "If a union contains a non-static data member of
   reference type the program is ill-formed." */
Checked DeclarationRules::no_reference_in_union(Class of, Location at,
                                                Name name, Type type)
{
    if (of.key() != ClassKey::Union || !type.as_reference())
        return done;
    return context.ill_formed(at, "class.union",
                              "union member '{}' has reference type '{}'", name,
                              type);
}

/* [impl.clang] (clang's words, -Wnested-anon-types) */
static void nested_anonymous(Context &context, Location at, const char *what)
{
    if (std::string_view(what) == "union")
        context.pedantic_extension(at, "nested-anon-types",
                                   "anonymous types declared in an anonymous "
                                   "union are an extension");
    else
        context.pedantic_extension(at, "nested-anon-types",
                                   "anonymous types declared in an anonymous "
                                   "struct are an extension");
}

/* /1: "Each member-declaration in the member-specification of an anonymous
   union shall either define a non-static data member or be a
   static_assert-declaration. ... Nested types, anonymous unions, and
   functions shall not be declared within an anonymous union" (an anonymous
   union in it is one of its members, which every compiler takes); /2: "An
   anonymous union shall not have private or protected members" */
static Checked anonymous_member(Context &context, Declaration member,
                                const char *what)
{
    if (auto data = member.as_data_member()) {
        /* [impl.clang]: a class defined in it without a name */
        auto inner = data->type().element_type().as_class();
        if (inner && Declaration(*inner).name() == Name(0) &&
            inner->scope() == member.scope())
            nested_anonymous(context, Declaration(*inner).where(), what);
        const char *access = "private";
        if (member.member_access() == MemberAccess::Public)
            return done;
        if (member.member_access() == MemberAccess::Protected)
            access = "protected";
        return context.ill_formed(member.where(), "class.union.anon",
                                  "anonymous {} cannot contain a {} data "
                                  "member",
                                  what, access);
    }
    if (member.as_static_assert())
        return done;
    if (auto function = member.as_function())
        if (function->is_implicit())
            return done;
    if (member.as_function() || member.as_template())
        return context.ill_formed(member.where(), "class.union.anon",
                                  "functions cannot be declared in an "
                                  "anonymous {}",
                                  what);
    if (member.as_variable())
        return context.ill_formed(member.where(), "class.union.anon",
                                  "static data member '{}' not allowed in "
                                  "anonymous {}",
                                  member.name(), what);
    /* (the unnamed class of a member declared with it) */
    if (auto c = member.as_class(); c && member.name() == Name(0))
        return done;
    if (member.as_class() || member.as_type_alias() || member.as_enumeration())
        return context.ill_formed(member.where(), "class.union.anon",
                                  "types cannot be declared in an anonymous "
                                  "{}",
                                  what);
    return done;
}

/* /1: "The names of the members of an anonymous union shall be distinct from
   the names of any other entity in the scope in which the anonymous union is
   declared.  For the purpose of name lookup, after the anonymous union
   definition, the members of the anonymous union are considered to have been
   defined in the scope in which the anonymous union is declared." */
Checked DeclarationRules::bind_anonymous(Class c, const char *what)
{
    Failures failed;
    for (Declaration member : c.members()) {
        auto data = member.as_data_member();
        if (!data)
            continue;
        if (auto inner = data->anonymous_class())
            failed.add(bind_anonymous(*inner, what));
        if (member.name() == Name(0))
            continue;
        auto previous = context.scope().find(member.name());
        auto owner = context.scope().owner();
        bool of_class =
            owner && owner->as_class() && owner->name() == member.name();
        if (previous || of_class) {
            failed.add(context.ill_formed(member.where(), "class.union.anon",
                                          "member of anonymous {} "
                                          "redeclares '{}'",
                                          what, member.name()));
            if (previous)
                context.note(previous->where(), "previous declaration is here");
            continue;
        }
        context.declare_using(member.where(), member);
    }
    if (failed)
        return failed.failed();
    return done;
}

/* (a name declared by bind_anonymous is none of the class's member list) */
void DeclarationRules::names_accessed(Class c, MemberAccess access,
                                      bool written)
{
    for (Declaration member : c.members()) {
        auto data = member.as_data_member();
        if (!data)
            continue;
        if (auto inner = data->anonymous_class())
            names_accessed(*inner, access, written);
        LookupResult found = context.lookup_in(context.scope(), member.name());
        for (auto it = found.begin(); it != found.end(); ++it)
            if (it.entry().is_using() && *it == member)
                context.member_accessed(it.entry().introduction(), access,
                                        written);
    }
}

/* /2: "Anonymous unions declared in a named namespace or in the global
   namespace shall be declared static.  Anonymous unions declared at block
   scope shall be declared with any storage class allowed for a block-scope
   variable, or with no storage class." */
Checked DeclarationRules::anonymous_variable(Class c, Type type,
                                             const DeclSpecifiers &specifiers)
{
    SyntaxElement at = specifiers.anonymous;
    bool block = context.scope().is_block();
    bool static_ = specifiers.storage.kind == StorageClass::Static;
    auto owner = context.scope().owner();
    bool unnamed = owner && owner->name() == Name(0);
    if (!block && !static_ && !unnamed)
        return context.ill_formed(at, "class.union.anon",
                                  "anonymous unions at namespace or global "
                                  "scope must be declared 'static'");
    if (specifiers.storage.kind != StorageClass::None && (!static_ || block))
        return context.not_yet(at, "class.union.anon",
                               "an anonymous union of a block with a storage "
                               "class");
    if (type.is_dependent() || type.qualifiers().any())
        return context.not_yet(at, "class.union.anon",
                               "a dependent or cv-qualified anonymous union "
                               "variable");
    StorageDuration duration = StorageDuration::Static;
    if (block)
        duration = StorageDuration::Automatic;
    Variable object =
        context.declare_variable(context.location(at), Name(0), type,
                                 {.duration = duration,
                                  .constexpr_ = false,
                                  .internal = static_,
                                  .defined = true,
                                  .inline_ = false});
    c.become_anonymous(context, object);
    if (Checked bound = bind_anonymous(c, "union"); !bound)
        return bound;
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .written = at});
    auto made =
        initialization.default_initialize(at, context.location(at), type);
    if (!made)
        return made.failure();
    if (*made)
        context.initialize_variable(object, **made);
    auto known = destroyed(at, object);
    if (!known)
        return known.failure();
    return done;
}

/* [class.union.anon]/4: "At most one variant member of a union may have a default
   member initializer." (clang's words) */
Checked DeclarationRules::one_variant_initializer(
    Class defined, const OwnedArray<DeferredInitializer> &initializers)
{
    if (defined.key() != ClassKey::Union)
        return done;
    Optional<Declaration> first;
    for (const DeferredInitializer &deferred : initializers) {
        if (deferred.locks)
            continue;
        /* (a member of an anonymous union or struct is a part of a variant
           member; one of a nested class is none of the union's) */
        Optional<Declaration> variant = deferred.member;
        while (variant &&
               !(variant->scope().owner() == Optional<Declaration>(defined)))
            variant = variant->scope().owner()->as_class()->anonymous_object();
        if (!variant)
            continue;
        if (first && !(*first == *variant))
            return context.ill_formed(deferred.member.where(), "class.union",
                                      "initializing multiple members of "
                                      "union");
        first = variant;
    }
    return done;
}

} // namespace cplusplus::sema2
