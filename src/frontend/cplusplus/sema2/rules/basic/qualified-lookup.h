/*
 * qualified-lookup.h: [basic.lookup.qual] Qualified name lookup: the
 * entity a nested-name-specifier nominates, and a name looked up in it.
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"
#include "name-lookup.h"

#include <type_traits>

namespace cplusplus::sema2
{

/* [basic.lookup.qual]/1: what a nested-name-specifier nominates: the
   global namespace, a namespace, a class or an enumeration, one of them,
   made only by its constructor (no empty region: before the first name
   the search is unqualified, an Optional's none) */
class QualifiedRegion
{
    template <typename T> friend class cplusplus::Optional;
    QualifiedRegion() = default;

  public:
    enum class Kind : uint8_t { Global, Namespace, Class, Enumeration };
    static QualifiedRegion global(Scope global)
    {
        return {Kind::Global, global, none_value};
    }
    static QualifiedRegion of_namespace(Namespace n)
    {
        return {Kind::Namespace, n.members(), n};
    }
    static QualifiedRegion of_class(Class c)
    {
        return {Kind::Class, c.members(), c};
    }
    static QualifiedRegion of_enumeration(Enumeration e)
    {
        return {Kind::Enumeration, e.members(), e};
    }
    Kind kind() const
    {
        return kind_;
    }
    /* the scope of its members */
    Scope members() const
    {
        return *scope;
    }
    /* the namespace, class or enumeration (none: the global namespace) */
    Optional<Declaration> owner() const
    {
        return owner_;
    }
    /* [basic.lookup.qual]/1: the declaration of `name` in the region, if
       one is: [namespace.qual], [class.qual], an enumerator of an
       enumeration ([dcl.enum]/11) */
    Optional<Declaration> lookup(Name name) const;

  private:
    QualifiedRegion(Kind kind, Scope scope, Optional<Declaration> owner)
        : kind_(kind), scope(scope), owner_(owner)
    {
    }
    Kind kind_{};
    /* (always set: an Optional only for the empty state Optional makes) */
    Optional<Scope> scope;
    Optional<Declaration> owner_;
};
static_assert(!std::is_default_constructible_v<QualifiedRegion>);

/* [basic.lookup.qual]/1: the declarations of a name in a region, an
   overload set among them; of a namespace with its inline namespace set
   ([namespace.qual]/2) */
class QualifiedNameRules
{
  public:
    explicit QualifiedNameRules(Context &context) : context(context)
    {
    }
    /* [namespace.qual]/2: S(X, m), the declarations of `name` in `region`
       (of a namespace, in it or, if it has none, its inline namespace
       set); empty when there are none ([namespace.qual]/3's error is the
       caller's: what it names differs, not_found_in) */
    Analysed<LookupResult> lookup(QualifiedRegion region, Name name,
                                  Location at,
                                  LookupFor which = LookupFor::Any);
    /* ... for a call with the arguments, which a watched search is told with
       (prefix-fact.h) */
    Analysed<LookupResult> lookup_called(QualifiedRegion region, Name name,
                                         Location at,
                                         const Context::SearchedWith &searched);
    /* ... for a using-declarator, which may name what a using_if_exists one
       did not find */
    Analysed<LookupResult> introduced(QualifiedRegion region, Name name,
                                      Location at,
                                      LookupFor which = LookupFor::Any);
    Analysed<LookupResult> lookup(QualifiedRegion region, Name name,
                                  SyntaxElement at,
                                  LookupFor which = LookupFor::Any)
    {
        return lookup(region, name, context.location(at), which);
    }

    /* [impl.clang]: the error in a qualified name of what the parse kept as
       tokens of `written`, whose names it did not find or could not use;
       done: the names are not what is wrong */
    Checked kept_names(SyntaxElement written);

  private:
    Checked kept_name(CheckedSpan<const SyntaxElement> names, bool global,
                      bool qualifies);
    Context &context;
};

/* [basic.lookup.qual]/1: "If a name, template-id, or decltype-specifier
   is followed by a ::, it shall designate a namespace, class, enumeration,
   or dependent type" */
Analysed<QualifiedRegion> nested_name_specifier(Context &context,
                                                NestedNameSpecifier written,
                                                bool declarator = false);

/* [namespace.udecl]/20: the type that `found`, a using-declarator with
   typename of a class template, names in the template (none: another
   declaration) */
Optional<Type> introduced_typename(Context &context, Declaration found);

/* [temp.dep.type]/7.2: what a nested-name-specifier names: a region, or
   a dependent type ([temp.res]/5: its members are known at
   instantiation) */
struct Qualifier {
    Optional<QualifiedRegion> region;
    Optional<Type> dependent;
    /* the names written before the dependent type */
    WrittenQualifier written;
    /* the alias the dependent type's innermost name is */
    WrittenAlias alias;
};
/* [expr.prim.id.dtor], [basic.lookup.qual]/6: what `I::~J` names of a
   scalar: the type `I`, and the region it was looked up in, where `J` is
   too (none: by unqualified lookup); of a class the region alone */
struct QualifyingScalar {
    Optional<Type> named;
    Optional<QualifiedRegion> searched;
};
/* (`object`: of the object of a class member access, where the first name is
   looked up first, [basic.lookup.classref]/4; `declarator`: a declarator-id's, whose nested classes are named as in
   the member declared, [class.access]/6; `scalar`: a pseudo-destructor's,
   whose last name may be a scalar type's: no region then;
   `members_searched`: a member of the class named last is looked up, so that
   class is instantiated, [temp.inst]/2) */
Analysed<Qualifier> qualifier(Context &context, NestedNameSpecifier written,
                              bool declarator = false,
                              Optional<QualifyingScalar &> scalar = none_value,
                              Optional<Type> object = none_value,
                              bool members_searched = true);

/* [temp.names]/3: a `<` after a name that is no template's is less-than.
   What the parser, which cannot tell which specialization C is, read as the
   nested-name-specifier C::v<1>:: because v is another one's template: here v
   is a static data member or an enumerator */
struct ComparedMember {
    QualifiedRegion region;
    SyntaxElement identifier;
    /* the operators and what is between them */
    SyntaxElement less, right, greater;
};
/* (none: a nested-name-specifier) */
Analysed<Optional<ComparedMember>> compared_member(Context &context,
                                                   NestedNameSpecifier written);

/* [class.qual]/2: `found`, looked up in `c`, is its injected-class-name (no
   base's) */
bool names_own_class(const LookupResult &found, Class c);

/* clang: "no member named 'x' in 'S'" (`what`: member or type), "... in
   namespace 'N'", "... in the global namespace" */
[[gnu::cold, gnu::noinline]] Failed not_found_in(Context &context,
                                                 SyntaxElement id,
                                                 QualifiedRegion region,
                                                 const char *what);

} // namespace cplusplus::sema2
