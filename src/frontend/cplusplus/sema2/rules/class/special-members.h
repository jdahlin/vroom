/*
 * special-members.h: [special] what the implicit special member functions
 * of a class can do with its subobjects: whether its implicit default
 * constructor ([class.default.ctor]/2) and copy assignment operator
 * ([class.copy.assign]/7) are deleted, and what a written constructor must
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
        Inaccessible,         /* /2.7: an inaccessible one */
    };
    Reason reason{};
    Subobject subobject;
    /* the subobject's class (NoDefaultConstructor, Inaccessible) */
    Optional<Class> class_;
};

/* [class.copy.assign]/1, /3: the assignment operators a class declares
   that copy or move it */
struct DeclaredAssignments {
    uint32_t any = 0;
    uint32_t copy = 0;
    uint32_t move = 0;
    /* the defaulted ones, counted apart ([class.copy.assign]/12: each
       does what the implicit one does, but its declaration, access and
       parameter type are its own) */
    uint32_t defaulted = 0;
};

/* [class.copy.assign]/9, /7: the implicit copy assignment operator of a
   class, or the one chosen for a subobject: trivial (its bytes copied),
   non-trivial (a function to call: not lowered yet), or deleted */
enum class AssignmentKind : uint8_t { Trivial, NonTrivial, Deleted };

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
    /* clang's note on why the implicit default constructor of `c` is
       deleted */
    [[gnu::cold, gnu::noinline]] void
    deleted_default_constructor_because(Class c);
    /* [class.base.init]/9: clang's error at the written constructor
       `constructor` of `of` that leaves `missing` uninitialized */
    [[gnu::cold, gnu::noinline]] Failed
    must_initialize(Function constructor, Class of,
                    const UninitializedSubobject &missing);

    /* [temp.inst]/4: the default constructors that initialize the bases and
       members of `of` that `initialized` does not name are used (or that
       of `c`): instantiated classes' are to be defined */
    void use_default_constructors(Class of,
                                  CheckedSpan<const Declaration> initialized);
    void use_default_constructor(Class c);

    static DeclaredAssignments declared_assignments(Class c);
    /* [class.copy.assign]/7, /9: the implicit copy assignment operator of
       `c` (which declares no copy or move assignment operator) */
    AssignmentKind implicit_copy_assignment(Class c);
    /* clang's notes on why it is deleted */
    [[gnu::cold, gnu::noinline]] void deleted_assignment_because(Class c);

  private:
    /* why a subobject of type `type` of `of` (a base class subobject when
       `base`) cannot be default-initialized */
    Optional<UninitializedSubobject::Reason>
    default_initialization(Class of, Type type, bool base);
    /* the assignment chosen for a subobject of type `type` */
    AssignmentKind subobject_assignment(Type type);
    Context &context;
};

} // namespace cplusplus::sema2
