/*
 * special-members.h: [special] what the implicit special member functions
 * of a class can do with its subobjects: whether its implicit default
 * constructor ([class.default.ctor]/2), its copy and move members
 * (implicit-members.cpp) are deleted, and what a written constructor must
 * initialize itself ([class.base.init]/9).  One rule per question, shared
 * by the analysis of the implicit member and of the written one; clang's
 * notes say which subobject is the reason.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* a base or non-static data member of a class, as a subobject an implicit
   special member function initializes or assigns */
struct Subobject {
    Optional<BaseClass> base;
    Optional<DataMember> member;
};

/* [class.default.ctor]/2, [class.base.init]/9: why a subobject cannot be
   default-initialized from the class's constructors */
struct UninitializedSubobject {
    enum class Reason : uint8_t {
        Reference,            /* /2.3: of reference type */
        Const,                /* /2.4: const, not const-default-
                                 constructible */
        NoDefaultConstructor, /* /2.7: no default constructor */
        Ambiguous,            /* ... overload resolution finds several */
        Inaccessible,         /* /2.7: an inaccessible one */
        Deleted,              /* /2.7: a deleted one */
        Variant,              /* /2.1: a union's member with a non-trivial
                                 one */
        Destructor,           /* /2.8: a deleted or inaccessible destructor */
    };
    Reason reason{};
    Subobject subobject;
    /* the subobject's class (NoDefaultConstructor, Inaccessible) */
    Optional<Class> class_;
};

/* [class.copy.ctor]/1, /2, [class.copy.assign]/1, /3: which copy or move
   member a function is */
enum class CopyMember : uint8_t {
    CopyConstructor,
    MoveConstructor,
    CopyAssignment,
    MoveAssignment,
};

/* [class.copy.ctor]/10, [class.copy.assign]/7: why a defaulted one is
   defined as deleted */
struct DeletedBecause {
    enum class Reason : uint8_t {
        Reference,       /* assigned: a reference member */
        Const,           /* assigned: a const member of non-class type */
        RvalueReference, /* copied: a member of rvalue reference type */
        Member,          /* no usable corresponding member */
        Destructor,      /* no usable destructor */
        Variant,         /* a union's member with a non-trivial one */
    };
    Reason reason{};
    Subobject subobject;
    /* the subobject's class (Member, Destructor, Variant) */
    Optional<Class> class_;
};

Class variant_class(Class c);

/* [class.copy.ctor]/1, /2, [class.copy.assign]/1, /3: the copy or move
   member of `c` that `f`, a member of it, is; none of another function */
Optional<CopyMember> copy_member(Function f, Class c);

class InitializationRules;

class SpecialMemberRules
{
  public:
    explicit SpecialMemberRules(Context &context) : context(context)
    {
    }
    /* [class.default.ctor]/2: `c` can be default-initialized: a declared
       default constructor (its access is its user's to check), or an
       implicit one that is not deleted */
    bool default_constructible(Class c);
    /* the first base or member of `of`, other than those `initialized`
       names and members with a default member initializer, that a
       constructor of `of` cannot default-initialize */
    Optional<UninitializedSubobject> uninitialized_subobject(
        Class of, CheckedSpan<const Declaration> initialized, bool implicit);
    /* [dcl.fct.def.default]/3: "An explicitly-defaulted function that is not
       defined as deleted may be declared constexpr or consteval only if it
       is constexpr-compatible": those of `c`, just completed */
    void constexpr_defaulted(Class c);
    [[gnu::cold]] Failed not_constexpr(Location at, const char *what);
    /* clang's note on why the implicit default constructor of `c` is
       deleted (this and the others of why: nothing while errors are
       trapped, each subobject's class would be looked into again) */
    [[gnu::cold, gnu::noinline]] void
    deleted_default_constructor_because(Class c);
    void not_initialized_because(Class c, const UninitializedSubobject &why,
                                 const char *constructor);
    /* [class.inhctor.init]/1, [class.default.ctor]/2: a call at `at` of `f`,
       an inherited constructor, is one of a deleted function: the rest of
       the object cannot be default-initialized (said) */
    bool inherited_deleted(Function f, Location at);
    /* [class.base.init]/9: clang's error at the written constructor
       `constructor` of `of` that leaves `missing` uninitialized */
    [[gnu::cold, gnu::noinline]] Failed
    must_initialize(Location at, Class of,
                    const UninitializedSubobject &missing);

    Optional<Function> selected_default_constructor(Class c);
    /* ... whether it finds a deleted one, of a template or of several */
    bool chooses_deleted_default(Class c);
    /* ... or the deleted one, for a message on it */
    Function named_default_constructor(Class c);
    static bool has_constructor_template(Context &context, Class c);
    /* [class.dtor]/7: the destructor of `inner`, the class of a base or
       member of `of`, is neither deleted nor inaccessible from `of` */
    bool is_destructible(Class of, Class inner, bool base);
    bool deletes_destructor(Class c);
    /* clang's notes on why `c`'s destructor is deleted */
    void deleted_destructor_because(Class c);
    /* ... [class.dtor]/7: no operator delete for its virtual one */
    void missing_deallocation(Class c);
    /* [special]/1: `c`'s copy and move constructors and assignment
       operators declared implicitly where the class declares none, and
       what its defaulted ones are; done once, by what may use one */
    void declare_copies(Class c);
    struct SubobjectCalls {
        bool trivial = true;
        bool unknown = false;
        bool by_attribute = false;
        void add(SpecialMemberRules &rules, Class of);
    };
    SubobjectCalls subobject_calls(Class c);
    void settle_trivial_abi(Class c, bool usable);
    struct MicrosoftCalls {
        /* it has a copy constructor that is not deleted */
        bool copyable = false;
        /* a trivial one, and a trivial destructor */
        bool trivial = false;
        /* a trivial one, and it fits in a register */
        bool in_register = false;
    };
    MicrosoftCalls microsoft_calls(Class c);
    Checked parameters_destroyed(Function f);
    /* an object of `c` is copied and assigned as its bytes, whatever the
       argument: it declares no constructor template, copy or move member
       or destructor, and its subobjects' classes are plain too */
    bool is_plain(Class c);
    bool copies_bytes(Class c);
    /* [class.copy.ctor]/14, [class.copy.assign]/12: the implicit
       definition of `f`, a defaulted copy or move member that is used */
    Checked define_defaulted(Function f);
    Checked define_addressed(Function f);
    /* clang's note at the use `at` of `f`, whose definition is ill-formed */
    [[gnu::cold]] void note_first_required(Location at, Function f);
    static bool is_copy_member(Function f);
    /* [class.inhctor.init]: the constructors `c`, just completed, inherits
       through its using-declarations declared (those of a constructor
       template where they are called) */
    void inherit_constructors(Class c);
    /* `c`'s constructor that is `constructor`, a base class's, inherited by
       a using-declaration at `at` (none: hidden by one of its own) */
    Optional<Function> inherited_constructor(Class c, Function constructor,
                                             Location at);
    /* ... the specializations for `arguments` of the constructor templates
       `c` inherits, through every class between (`converting`: of those that
       are not explicit) */
    Checked inherited_specializations(Class c,
                                      const ScratchFrame<Expression> &arguments,
                                      bool converting,
                                      OwnedArray<Function> &out);
    /* `f` is one of those (found again by each call that needs it) */
    static bool is_inherited_specialization(Function f);
    /* what a call of `f`, one with an ellipsis, with the converted
       `arguments` calls: no function passes on those of an ellipsis, so one
       that has a parameter for each */
    Analysed<Function>
    inherited_ellipsis(Function f, const ScratchFrame<Expression> &arguments);
    /* the definition of `f`, an inherited constructor that is used */
    Checked define_inherited(Function f);
    /* what it calls for its base classes: a call with its own parameters,
       declared in `parameters`, and the constructors called so */
    Analysed<Expression> forwarding_call(InitializationRules &initialization,
                                         Function constructor, Scope parameters,
                                         Location at);
    void subobject_constructors(Class of, Function constructor,
                                OwnedArray<Function> &out);
    /* [dcl.fct.def.default]/4: `f`, defaulted at `at` after its first
       declaration, defined there */
    Checked define_after_declaration(Function f, Location at);
    /* clang's error at the use of `f`, a defaulted copy or move member
       that is deleted, and its notes on why */
    [[gnu::cold, gnu::noinline]] Failed deleted_used(Location at, Function f);
    /* [class.prop]/1: a trivially copyable class */
    bool is_trivially_copyable(Class c);
    /* its non-triviality for the purposes of calls known */
    void prepare_calls(Type type);
    /* ... of the parameters and result of `f`, called or defined */
    void prepare_calls(Function f);

  private:
    void deleted_subobject_destructor(Class inner);
    /* why a subobject of type `type` of `of` (a base class subobject when
       `base`) cannot be default-initialized */
    Optional<UninitializedSubobject::Reason>
    default_initialization(Class of, Type type, bool base);
    /* what a defaulted copy or move member does with one subobject: the
       function overload resolution finds */
    struct Selected {
        bool usable = false;
        bool trivial = false;
        bool throwing = false;
        bool constexpr_ = false;
        bool refused = false;
    };
    /* ... of class `inner`, a subobject of `of` of qualification `cv`,
       from an object qualified as `from` */
    Selected selected(Class of, Class inner, CopyMember kind, CvQualifiers cv,
                      CvQualifiers from, bool base);
    /* the one of kind `kind` of `of`, whose parameter refers to an object
       qualified as `from`; `because` the first subobject that deletes it */
    Function::Defaulted defaulted_copy(Class of, CopyMember kind,
                                       CvQualifiers from,
                                       Optional<DeletedBecause> *because = {});
    void declare_copy(Class of, CopyMember kind, bool deleted);
    bool copies_atomic_class(Class c, CopyMember kind);
    [[gnu::cold]] Failed atomic_member_copied(Location at, DataMember member,
                                              Expression source);
    /* /8: "the implicitly-declared copy constructor ... X::X(const X&)
       if ...": every subobject's class has one that takes a const */
    bool copies_from_const(Class of, CopyMember kind);
    void deleted_copy_because(Function f);
    void deleted_copy_because(Class c, CopyMember kind, CvQualifiers from);
    Checked define_memberwise(Function f, CopyMember kind);
    Analysed<Expression> elements_assigned(Location at, Expression left,
                                           Expression right, uint32_t loops);
    Checked copied_subobjects(Function f, CopyMember kind, Location at,
                              Expression from);
    Checked assigned_subobjects(CopyMember kind, Location at, Expression from,
                                ScratchFrame<Statement> &statements);
    Context &context;
};

} // namespace cplusplus::sema2
