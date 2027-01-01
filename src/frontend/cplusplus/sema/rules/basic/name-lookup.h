/*
 * name-lookup.h: [basic.lookup.unqual] Unqualified name lookup, the
 * inline namespace set of [namespace.def]/7 and the using-directives of
 * [namespace.udir], which qualified lookup ([namespace.qual]/2) searches
 * too (doc/PLAN-sema.md).  The storage's own searches of one scope are
 * Context's (lookup_in, declarations_here); the rule over them, which may
 * report an ambiguity, is here.
 */
#pragma once

namespace cplusplus::sema
{

/* which declarations of the name a lookup considers */
enum class LookupFor : uint8_t {
    /* [basic.lookup]/1: all of them */
    Any,
    /* [basic.lookup.elab]/1: "ignoring any non-type names" */
    Type,
    /* [basic.lookup.qual]/1: before a ::, "only namespaces, types, and
       templates whose specializations are types" */
    Qualifier,
    /* [basic.lookup.udir]/1: "only namespace names are considered" */
    Namespace,
};

/* [basic.lookup.argdep]/2: the scopes a call's argument types are associated
   with, each once, in the order they are found */
class AssociatedScopes
{
  public:
    explicit AssociatedScopes(Scratch &scratch) : list(scratch)
    {
    }
    /* whether `scope` was not among them */
    bool add(Scope scope)
    {
        if (!known.insert(scope.index()))
            return false;
        list.append(scope);
        return true;
    }
    uint32_t size() const
    {
        return list.size();
    }
    Scope operator[](uint32_t i) const
    {
        return list[i];
    }

  private:
    ScratchFrame<Scope> list;
    IndexSet<ScopeIndex> known;
};

/* ... those of them that no base class is needed for */
class DirectScopes
{
  public:
    bool add(Scope scope)
    {
        return known.insert(scope.index());
    }

  private:
    IndexSet<ScopeIndex> known;
};

class NameLookup
{
  public:
    /* `found`, or the error of a use of an unresolved using-declaration */
    static Analysed<LookupResult> resolved(Context &context,
                                           Analysed<LookupResult> found,
                                           Name name, Location at);
    /* P2169R4: whether `d`, found by the name _, may be declared again, and
       whether `name`, declared again at `at` after `earlier` (none: by the
       same declaration), is such a name */
    static bool is_name_independent(Declaration d);
    static bool placeholder_again(Context &context, Name name, Location at,
                                  Optional<Declaration> earlier);

    explicit NameLookup(Context &context, LookupFor which = LookupFor::Any)
        : context(context), which(which)
    {
    }
    /* [basic.lookup.unqual]/1: the declarations of this name in the
       current scope or, outward, the first scope enclosing it that has
       one, a function's overloads among them ([over.load]) */
    Analysed<LookupResult> unqualified(Name name, Location at);
    Analysed<LookupResult> unqualified(Name name, SyntaxElement at)
    {
        return unqualified(name, context.location(at));
    }
    /* ... and stop at the scope `last` ([namespace.memdef]/3: a friend's
       "lookup ... shall not consider any scopes outside the innermost
       enclosing namespace") */
    Analysed<LookupResult> unqualified_within(Scope last, Name name,
                                              SyntaxElement at)
    {
        outermost = last;
        return unqualified(name, at);
    }
    /* the name is that of an operator with these operands */
    void of_operands(CheckedSpan<const Expression> given);
    /* [over.match.oper]/3.2: "except that all member functions are ignored":
       no class is searched */
    void ignore_members()
    {
        members_ignored = true;
    }
    /* [temp.dep.candidate]/1: the lookup as it was at a template's
       definition: a namespace's or block's declarations made from `limit`
       on are not found, nor what the using-directives written from there on
       nominate, and it goes on outward */
    void before(DeclarationIndex limit)
    {
        horizon = limit;
    }
    /* [namespace.def]/7: the namespaces of `region`'s inline namespace
       set, itself among them, that declare `name` (a using-declaration
       declares no member) */
    void declaring(Scope region, Name name, ScratchFrame<Scope> &out);
    /* [namespace.def]/7: the declarations of this name in `region` and its
       inline namespace set */
    Analysed<LookupResult> in_scope(Scope region, Name name, Location at);
    Analysed<LookupResult> in_scope(Scope region, Name name, SyntaxElement at)
    {
        return in_scope(region, name, context.location(at));
    }
    /* [namespace.qual]/2: S(X, m), of a namespace: its and its inline
       namespace set's declarations or, there being none, those of the
       namespaces their using-directives nominate */
    Analysed<LookupResult> in_namespace(Scope region, Name name, Location at);
    /* [basic.lookup.argdep]/2: the namespace `region` added to the
       associated namespaces `set`, with the inline namespaces around and
       in it, transitively (each one added is an associated namespace the
       rule applies to in turn) */
    template <typename Scopes>
    static void associated_namespace(Scope region, Scopes &set);
    /* two declarations of one entity: a C language linkage function's or
       variable's in two namespaces ([dcl.link]/6), two typedef-names of
       one type */
    static bool same_entity(Declaration a, Declaration b);
    /* [basic.scope.hiding]/2: `d`'s name hides the class's or
       enumeration's `type` in one scope */
    static bool hides(Declaration d, Declaration type);
    /* ... any class's or enumeration's */
    static bool hides(Declaration d);

    /* [basic.lookup]/1, [basic.lookup.elab]/1: the declaration of `name` in
       `region` itself that this lookup considers, a class or enumeration
       another name hides there too */
    Optional<Declaration> considered(Scope region, Name name) const;
    bool declared_inline(Scope region, Name name) const;
    /* prefix-fact.h: the parse of `written`, a body that is not analysed
       yet and may never be, went by what its names are: told of those that
       are a type, a template or a namespace */
    void tell_parsed(SyntaxElement written);

  private:
    void tell_brought(const LookupResult &found, Name name) const;
    /* [namespace.udir]/2: a nominated namespace, and the namespace "which
       contains both the using-directive and the nominated namespace", as
       whose members its names appear to an unqualified lookup */
    struct Nominated {
        Scope region;
        Scope appears_in;
        /* the using-directive, and that of the list whose namespace has it */
        uint32_t token = UINT32_MAX;
        Optional<uint32_t> through;
    };
    struct Nominations {
        Nominations(Scratch &scratch, Name name) : name(name), list(scratch)
        {
        }
        Name name; /* looked up */
        ScratchFrame<Nominated> list;
        IndexSet<ScopeIndex> known;
    };
    /* the introductions found, one for each entity */
    struct Found {
        explicit Found(Scratch &scratch) : list(scratch)
        {
        }
        ScratchFrame<Declaration> list;
        IndexSet<DeclarationIndex> targets;
    };
    /* the namespaces the using-directives of `region` nominate, and
       (/4: "is transitive") theirs, into `nominated`; `directive`: the
       namespace the first directive is in */
    void nominations(Scope directive, Scope region, Nominations &nominated,
                     Optional<uint32_t> through = none_value);
    /* the unit depends on the directives that nominated the i'th */
    void found_through(const Nominations &nominated, uint32_t i) const;
    /* the introductions of `name` that `region` and its inline namespace
       set declare and the lookup considers, each entity once */
    void collect(Scope region, Name name, Found &found);
    void add(Declaration introduction, Found &found);
    /* [namespace.udir]/6: `found` as one result, or an ambiguity */
    Analysed<LookupResult> together(const ScratchFrame<Declaration> &found,
                                    Name name, Location at);
    bool considers(Declaration target) const;
    /* whether some of what is declared by now is not found, nearly always
       false */
    bool limited() const
    {
        return horizon || context.waiting_body;
    }
    /* what is declared from it on in `region` is not found (none: all is, a
       class's members wherever they are declared) */
    Optional<DeclarationIndex> limit_in(Scope region) const;
    /* the declarations of `name` in `region` alone, before that */
    LookupResult declared_in(Scope region, Name name) const;
    /* whether the using-directive of `region` was written before that */
    bool follows(Scope region, UsingDirectiveIndex directive) const;
    /* [impl.sema]: a declaration of the name in `region` or its inline
       namespace set was refused */
    Optional<uint32_t> refused(Scope region, Name name) const;
    Context &context;
    LookupFor which;
    Optional<Scope> outermost;
    Optional<DeclarationIndex> horizon;
    std::array<Optional<StoredType>, 2> operands = {};
    bool members_ignored = false;
};

template <typename Scopes>
void NameLookup::associated_namespace(Scope region, Scopes &set)
{
    if (!set.add(region))
        return;
    for (auto inner = region.first_inline_namespace(); inner;
         inner = inner->next_inline())
        associated_namespace(inner->members(), set);
    if (auto owner = region.owner())
        if (auto namespace_ = owner->as_namespace();
            namespace_ && namespace_->is_inline())
            associated_namespace(*region.enclosing(), set);
}

} // namespace cplusplus::sema
