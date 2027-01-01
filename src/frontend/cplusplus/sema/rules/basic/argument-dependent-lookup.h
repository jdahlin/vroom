/*
 * argument-dependent-lookup.h: [basic.lookup.argdep] Argument-dependent
 * name lookup, as one operation (doc/PLAN-sema.md): the associated
 * namespaces of a call's argument types, the suppression of /3, and the
 * functions found in them.  The call's analysis takes the declarations;
 * the inline namespace closure of /2 is NameLookup's.
 */
#pragma once

#include "name-lookup.h"

namespace cplusplus::sema
{

class ArgumentDependentLookup
{
  public:
    /* the lookup of `name` for a call with `arguments`, after unqualified
       lookup found `unqualified` (X; [basic.lookup.argdep]/3); none when
       not `performed` (/1: a qualified or parenthesized name) */
    ArgumentDependentLookup(Context &context, Name name,
                            LookupResult unqualified,
                            const ScratchFrame<Expression> &arguments,
                            bool performed = true);
    ArgumentDependentLookup(const ArgumentDependentLookup &) = delete;
    ArgumentDependentLookup &
    operator=(const ArgumentDependentLookup &) = delete;
    /* the next function or function template of Y that X does not hold
       (each once: a function is a member of one namespace, and each
       namespace is in the set once); none after the last */
    Optional<Declaration> next();
    /* `name` is an operator function's, looked up for the operands of an
       operator expression (Context::EarlyLookup) */
    void for_operands(const ScratchFrame<Expression> &operands);
    /* the operands' types, each when it says what the operand converts to
       (Context::EarlyLookup) */
    static std::array<Optional<Type>, 2>
    told_operands(Context &context, CheckedSpan<const Expression> operands);
    static Context::SearchedWith
    searched_operands(Context &context, CheckedSpan<const Expression> operands);
    /* `name` is called with the arguments: told of the search as
       (prefix-fact.h) */
    void for_call(const ScratchFrame<Expression> &arguments);
    static Context::SearchedWith
    searched_by_call(Context &context, CheckedSpan<const Expression> operands);
    /* `lookup` of the name of an operator or a call, of the namespace
       `qualified` or unqualified, watched: told as a search with the
       operands, at the token `from` when that is not here */
    static Analysed<LookupResult>
    found_for(Context &context, NameLookup &lookup, Optional<Scope> qualified,
              Name name, Location at, Context::SearchedWith operands,
              uint32_t from = UINT32_MAX);
    /* a declaration since Context::early_end is one an early lookup would
       have found, and its call might have chosen */
    static bool early_ones_stale(Context &context);
    /* whether what is associated with `type` is of the namespace `region`
       alone, which unqualified lookup has searched */
    static bool associates_only(Type type, Scope region);

    /* the namespace std when its library is vroom's own, whose iterators are
       pointers (src/headers/cxx/README.md) */
    static Optional<Scope> library_of_ours(Context &context);

  private:
    static Analysed<LookupResult> found_in(NameLookup &lookup,
                                           Optional<Scope> qualified, Name name,
                                           Location at);
    /* [basic.lookup.argdep]/2: the namespaces associated with `type` */
    void associate(Type type);
    void associate_member(Declaration member);
    static Optional<Specialization> specialization_named(Expression argument);
    /* /2.2: a class, its direct and indirect base classes (each by its
       class scope among the namespaces: its hidden friends are searched,
       /4.3) and the class of which it is a member */
    /* (`base`: as a base class of one, whose own class is not associated) */
    void associate_class(Class c, bool base = false);
    void associate_arguments(Specialization list);
    void associate_namespace_of(Declaration entity, bool base = false);
    /* `d` is in X, or was found in a scope searched before: a friend of
       several associated classes, one brought by a using-declaration */
    bool found_before(Declaration d);
    bool met_before(Declaration d);
    void found_in(Scope region);
    /* `of_class` has no definition so far: Context::EarlyLookup */
    void record_undefined(Scope of_class);
    /* [basic.lookup.argdep]/4: a namespace's declaration in Y, with the
       module units of the instantiation context and of the associated
       entities */
    bool is_visible(Declaration d) const;
    void associate_module(Declaration entity, Scope region);

    Context &context;
    Name name;
    LookupResult unqualified;
    AssociatedScopes namespaces;
    /* when the compile is watched: those of `namespaces` that no base class
       is needed for, and the classes whose bases gave the others */
    DirectScopes direct;
    OwnedArray<Class> derived{};
    /* the classes associated with their bases, the specializations with
       their template arguments, and the function types with theirs */
    IndexSet<DeclarationIndex> with_bases;
    IndexSet<DeclarationIndex> with_arguments;
    IndexSet<CompoundTypeIndex> function_types;
    uint32_t operand_count = 0;
    std::array<Optional<Type>, 2> operand_types = {};
    uint32_t with = 0; /* Context::searched_with, when watched */
    /* /4.4: the modules that associated entities are attached to, with the
       namespace of each */
    struct AttachedEntity {
        Name module;
        Scope region;
    };
    OwnedArray<AttachedEntity> attached;
    /* the namespace searched now (one past it), and where in it */
    uint32_t searched = 0;
    LookupResult::Iterator at;
    /* the declarations of X (from the first one of Y on: `compared`) and
       those found; of them the ones with C language linkage */
    IndexSet<DeclarationIndex> met;
    OwnedArray<Declaration> c_language{};
    bool compared = false;
    /* [ext:vcc_iterator_lookup]: those of `namespaces` from here on are
       searched only when the others have nothing */
    uint32_t last_resort = UINT32_MAX;
    bool found_one = false;
    /* of an associated class searched now, the next friend to look at */
    Optional<Class> befriending;
    Optional<FriendIndex> friend_at;
};

} // namespace cplusplus::sema
