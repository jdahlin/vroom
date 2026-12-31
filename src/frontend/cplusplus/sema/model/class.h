/*
 * class.h: [class] the semantic model's classes and their non-static data
 * members (doc/PLAN-sema.md).
 */
#pragma once

#include "declaration.h"
#include "expression.h"
#include "function.h"
#include "scope.h"
#include "type.h"
#include "iterator.h"
#include "instantiation.h"

namespace cplusplus::sema
{

/* [abi:non-trivial-parameters]: how an object of a class is passed and
   returned: by its bytes or through memory; Unsettled: its copy and move
   members were not looked at; Unknown: no rule here says ([impl.clang]) */
enum class ClassCalls : uint8_t { Unsettled, Trivial, Nontrivial, Unknown };
/* the copies and assignments of a class: Plain are its bytes' and call nothing
   the program declared; of the Other ones a class known to be trivially
   copyable has Trivial ones ([class.prop]/1) */
enum class ClassCopies : uint8_t { Unsettled, Plain, Other, Trivial };

/* [class.pre]/1: class-key */
enum class ClassKey : uint8_t {
    Class,
    Struct,
    Union,
};

class Class;
class Closure;

/* [class.derived]/2: a direct base class of a class, its access
   ([class.access.base]) and its offset ([abi:class-types]) */
struct BaseClass;
struct DependentBaseRecord;

/* [abi:class-types]: what laying a class out establishes: sizeof(C),
   align(C), dsize(C) (the bytes another subobject may not reuse) and
   whether it is a POD for the purpose of layout */
struct LaidOutClass {
    uint64_t size = 0;
    uint32_t alignment = 0;
    /* what its subobjects need of `alignment` (AAPCS64 B.6) */
    uint32_t natural_alignment = 1;
    uint64_t data_size = 0;
    bool pod_for_layout = false;
    /* the size of the largest empty class subobject in it (itself included),
       0 of none */
    uint32_t largest_empty = 0;
    /* nvsize(C), nvalign(C): without its virtual bases */
    uint64_t nonvirtual_size = 0;
    uint32_t nonvirtual_alignment = 0;
    /* [abi:class-types], Microsoft's: the alignment its declarations (and
       its subobjects') require, which #pragma pack does not lower, and
       whether the subobjects at its ends take no bytes */
    uint32_t required_alignment = 1;
    bool ends_with_empty = false;
    bool leads_with_empty = false;
    /* ... Class::has_leading_table_pointer, base_table_pointer */
    bool leading_table_pointer = false;
    uint32_t base_table_pointer = 0;
};

/* what the language says of a class once it is complete (ClassCompletion,
   rules/class/class-completion.h), each read by the query of its name */
struct ClassProperties {
    bool standard_layout = false;
    bool abstract = false;
    bool nontrivial_default_constructor = false;
    bool nontrivial_copy = false;
    bool nontrivial_destructor = false;
    bool restricted_destructor = false;
    bool undestroyable_subobject = false;
    bool declares_assignment = false;
    bool constexpr_destructor = false;
    bool constexpr_default_constructor = false;
    bool nothrow_destruction = false;
    bool literal = false;
    bool structural = false;
};

/* [class.bit]/2: an unnamed bit-field: no member, only what layout reads.
   `before`: the class's members declared before it have lower indexes */
struct UnnamedBitField {
    Type type;
    DeclarationIndex before;
    /* [ext:gnu_attributes] aligned(N) and packed on it */
    uint32_t alignment = 0;
    uint32_t width = 0;
    bool packed = false;
    /* of a pattern's, a width that depends on a template parameter */
    Optional<ExpressionIndex> dependent_width;
    /* the bit of its class it begins at, once laid out */
    uint32_t bit_offset = 0;
};

/* [class.dtor]/16: what a virtual destructor calls to free the object.  No
   `function`: the implicitly declared global one with these parameters,
   which takes a std::align_val_t the program has not declared */
struct DestructorDeallocation {
    Optional<Function> function;
    UsualParameters parameters;
};

/* a class's direct base classes, in the order of its base-clause (a range
   of the model, valid while tables grow) */
class BaseList
{
  public:
    class Iterator : public BidirectionalIterator<Iterator, BaseClass>
    {
      public:
        Iterator() = default;
        Iterator(const Storage *home, BaseIndex at) : home(home), at(at)
        {
        }
        BaseClass operator*() const;
        Iterator &operator++()
        {
            at = at.after(1);
            return *this;
        }
        Iterator &operator--()
        {
            at = at.before(1);
            return *this;
        }
        friend bool operator==(Iterator a, Iterator b)
        {
            return a.home == b.home && a.at == b.at;
        }

      private:
        const Storage *home{};
        BaseIndex at;
    };
    BaseList(const Storage &home, BaseIndex first, uint32_t count)
        : home(&home), first(first), count(count)
    {
    }
    Iterator begin() const
    {
        return {home, first};
    }
    Iterator end() const
    {
        return {home, first.after(count)};
    }
    [[nodiscard]] bool empty() const
    {
        return count == 0;
    }
    [[nodiscard]] uint32_t size() const
    {
        return count;
    }

  private:
    const Storage *home;
    BaseIndex first;
    uint32_t count;
};

class Class : public Declaration
{
    SEMA_HANDLE_OPTIONAL(Class)
    Class(const Storage &storage, DeclarationIndex record)
        : Declaration(storage, record)
    {
    }
    /* [class.mem]/1: the region of its member-specification */
    inline Scope members() const;
    /* [expr.prim.lambda.closure]/1: the lambda-expression's record, of a
       closure type (closure.h) */
    Optional<Closure> closure() const;
    bool is_closure() const;
    /* [temp.spec]/4: the specialization it is, if one */
    Optional<Specialization> specialization() const;
    /* [temp.local]/1: of a class template's definition, or of a partial
       specialization's, the class template */
    Optional<Template> class_template() const;
    /* [temp.inst]/1: a specialization's: the class its definition was
       instantiated from, the primary's or a partial specialization's
       (none: not instantiated) */
    Optional<Class> instantiation_pattern() const;
    /* [temp.class.spec.mfunc]/1: the arguments of the template that class
       is the pattern of: a partial specialization's deduced ones, else the
       specialization's own */
    Specialization instantiation_arguments() const;
    /* [temp.inst]/2: its instantiated definition's state */
    Instantiation instantiation() const;
    bool hack_whole() const;
    void hack_settle() const;
    Explicitly explicitly() const;
    /* [class.friend]/1: `d` is a friend of it */
    bool is_friend(Declaration d) const;
    /* a friend is a specialization of the class template of pattern `c` */
    bool befriends_specialization_of(Class c) const;
    /* [basic.lookup.argdep]/4.3: its first friend (a cursor of
       Context::next_hidden_friend) */
    Optional<FriendIndex> first_friend() const;
    /* the friend at `cursor` (first_friend() to begin with), which moves to
       the next */
    Optional<Declaration> next_friend(Optional<FriendIndex> &cursor) const;
    /* its unnamed bit-fields: a cursor, and the one at it, which moves to
       the next */
    /* what Microsoft's layout of it established (LaidOutClass) */
    uint32_t required_alignment() const;
    bool ends_with_empty() const;
    bool leads_with_empty() const;
    /* [abi:class-types], Microsoft's: it begins with a virtual function table
       pointer, its own or its primary base's, which a class derived from it
       shares */
    bool has_leading_table_pointer() const;
    /* ... the offset of the pointer to its virtual base table, its own or
       that of the first non-virtual base with one (it has virtual bases) */
    uint32_t base_table_pointer() const;
    Optional<UnnamedBitFieldIndex> first_unnamed_bit_field() const;
    UnnamedBitField
    next_unnamed_bit_field(Optional<UnnamedBitFieldIndex> &cursor) const;
    /* an unnamed bit-field of a width in it, not its bases */
    bool has_unnamed_bits() const;
    /* layout: the unnamed bit-field at `at` begins at `bit` */
    void place_unnamed_bit_field(Context &context, UnnamedBitFieldIndex at,
                                 uint64_t bit) const;
    /* [class.pre]/1: the class-key of its first declaration */
    ClassKey key() const;
    /* whether a member-declaration failed: a name not found in the class may
       be its (no second error then) */
    bool has_lost_members() const;
    /* ... the class or a base */
    bool may_lack_members() const;
    /* [class.conv.fct]: whether it declares one itself */
    bool has_conversion_function() const;
    /* ... or declared not all it says: what was computed of the class may
       differ from the program's */
    bool has_failed_member() const;
    /* [class.access]: the accesses its non-static data members have, as
       MemberAccess bits */
    uint8_t data_member_access() const;
    /* [class.prop]/3: a standard-layout class (once it is complete) */
    bool is_standard_layout() const;
    /* [class.mem]/10: a non-static data member of it has a default member
       initializer (analysed or not) */
    bool has_default_member_initializer() const;
    /* [ext:clang_source_location]: one names the place of the constructor
       that uses it */
    bool initializers_name_place() const;
    /* [class.default.ctor]/3: its default constructor is trivial: no
       default member initializer, in it or in a member of class type */
    bool has_trivial_default_constructor() const;
    /* [class.prop]/2: a trivial class "has one or more eligible default
       constructors ..., all of which are trivial" ([ext:clang_type_traits] a
       deleted one too) */
    bool has_trivial_default() const;
    /* [class.derived]/2: its direct base classes */
    BaseList bases() const;
    /* [temp.dep.type]: a class template pattern's bases of dependent
       type, each with the count of bases written before it */
    uint32_t dependent_base_count() const;
    struct DependentBase {
        Type type;
        Location where;
        MemberAccess access{};
        bool virtual_ = false;
        uint32_t position = 0;
    };
    DependentBase dependent_base(uint32_t i) const;
    /* [class.derived]/2, [class.mi]/4: its base class subobjects of class
       `base` (direct or not; not itself): how many (more than one: a
       conversion to it is ambiguous, [conv.ptr]/3) and where the first
       one is ([abi:class-types]); the one walk of the base graph, which
       access ([class.access.base]) walks by its own rules */
    struct BaseSubobjects {
        uint32_t count = 0;
        uint64_t first_offset = 0;
        /* [class.mi]/4: the virtual base class the first one is in (or
           is): `first_offset` is then its offset within that base, whose
           own place the most derived class decides */
        Optional<DeclarationIndex> virtual_base;
    };
    BaseSubobjects find_base(Class base) const;
    BaseSubobjects base_subobjects(Class base) const; /* find_base, walked */
    /* [class.mi]/4: its virtual base classes, direct and indirect, each
       once, depth first; their offsets are a complete object's */
    BaseList virtual_bases() const;
    /* ... `base` among them */
    Optional<BaseClass> virtual_base(Class base) const;
    bool has_virtual_bases() const
    {
        return !virtual_bases().empty();
    }
    /* [abi:definitions]: a dynamic class: its objects have a virtual table
       pointer, for a virtual function or a virtual base class of it or of
       its bases */
    bool is_dynamic() const
    {
        return is_polymorphic() || has_virtual_bases();
    }
    bool derives_from(Class base) const
    {
        return find_base(base).count != 0;
    }
    /* [class.ctor]: it declares a constructor (and so no implicit default
       constructor, [class.default.ctor]/1) */
    /* (inherited ones too, [class.inhctor.init]) */
    bool has_constructors() const;
    bool inherits_constructors() const;
    /* [class.default.ctor]/1: its declared default constructor */
    Optional<Function> default_constructor() const;
    /* [over.match]: it declares more than one: which is called, if any, is
       overload resolution's to say
       (SpecialMemberRules::selected_default_constructor) */
    bool has_several_default_constructors() const;
    /* [class.default.ctor]/4: default-initialization does what the
       implicit default constructor does: none is declared, or the declared
       one is defaulted ([dcl.fct.def.default]/5) */
    bool default_constructor_is_implicit() const;
    /* [over.match]: the one overload resolution chose of several, or of a
       constructor template (none: not asked yet, or there is none) */
    Optional<Function> selected_default_constructor() const;
    /* the call of its default constructor, analysed where an object is
       default-initialized, with its default arguments
       ([dcl.fct.default]); none: no use of it was, or it does what the
       implicit one does */
    Optional<Expression> default_construction() const;
    /* whether it has none for an ill-formed default argument, reported */
    bool default_construction_refused() const;
    /* [class.base.init]/9: ... of its base `base` by `constructor` of this
       class (none: the implicit default one), when the call's default
       arguments name the constructor's place */
    Optional<Expression>
    base_construction_in(Class base, Optional<Function> constructor) const;
    void bind_base_construction(Context &context, Class base,
                                Optional<Function> constructor,
                                Expression call) const;
    /* [class.copy.ctor]/1: it declares a copy or move constructor (and so
       overload resolution chooses the copy, /6) */
    bool declares_copy_constructor() const;
    /* [dcl.init.aggr]/1: an aggregate class (no virtual function is
       analysed yet) */
    bool is_aggregate() const;
    /* [over.ass]/1: it declares an operator= or a template of one */
    bool declares_assignment() const;
    /* its destructor or one it calls is deleted or not public */
    bool has_restricted_destructor() const;
    /* [class.dtor]/7: a subobject's destructor deletes its defaulted one
       (once it is complete) */
    bool has_undestroyable_subobject() const;
    /* SpecialMemberRules::is_plain's answer, once asked */
    Optional<bool> is_plain() const;
    /* SpecialMemberRules::is_trivially_copyable was asked, and it is */
    bool is_trivially_copyable() const;
    /* ... and SpecialMemberRules::default_constructible's, of its implicit
       default constructor */
    Optional<bool> is_default_constructible() const;
    /* [special]/1: its implicit copy and move members are declared
       (SpecialMemberRules::declare_copies) */
    bool copies_declared() const;
    /* [class.copy.ctor]/11: its copy constructor may be other than
       trivial: it declares one, or a base's or member's may be */
    bool has_nontrivial_copy() const;
    /* [class.dtor]: its declared destructor */
    Optional<Function> destructor() const;
    /* its destructor, or its constructors, are written and not defined
       here: they make their code where that is */
    bool is_destroyed_elsewhere() const;
    bool is_constructed_elsewhere() const;
    /* Context::mark_constructed: its members are defined as they are needed */
    bool is_marked_constructed() const;
    /* [class.dtor]/10: its declared destructor when user-provided (none:
       the implicit one is called, or the defaulted one, defined as it) */
    Optional<Function> provided_destructor() const;
    /* [class.dtor]/16: the deallocation function its virtual destructor
       calls for a delete-expression, chosen where the destructor is defined
       (none: no virtual destructor of it is defined here) */
    Optional<DestructorDeallocation> deallocation() const;
    /* [class.dtor]/7: its defaulted virtual destructor is deleted, for want
       of a deallocation function to call */
    bool lacks_deallocation() const;
    /* [abi:rtti-layout]: the run-time library's __fundamental_type_info */
    bool is_fundamental_type_info() const;
    /* [class.dtor]/8: its destructor is not trivial */
    bool has_nontrivial_destructor() const;
    /* (after an error) a base or a data member of it, or of one of them, is
       of an incomplete type: what initializes it is not known */
    bool lacks_subobject() const;
    /* [temp.inst]: made from a template: a specialization, or a class
       within one; `how`: what an explicit instantiation says of it, its own
       ([temp.explicit]/4 can name a member class) or else that of the class
       around it */
    bool is_instantiated(Explicitly &how) const;
    /* [abi:vague-vtable]: the key function, "the first non-pure virtual
       function that is not inline at the point of class definition" (Apple's
       arm64, `later_counts`: nor declared inline after it); an
       instantiation has none */
    Optional<Function> key_function(bool later_counts = false) const;
    /* [impl.clang]: its virtual tables and type_info are its module unit's
       alone, key function or not: a class attached to a named module that no
       instantiation made */
    bool has_module_tables() const;
    void mark_lacking(Context &context);
    /* [dcl.constexpr]/5, [class.dtor]/9: its destructor is constexpr:
       declared so, or defaulted or implicit where those it calls are; and
       [basic.types]/10.5: it is a literal type (before it is
       complete, neither is ruled out) */
    bool has_constexpr_destructor() const;
    /* [class.default.ctor]/4: a default constructor of it is constexpr:
       declared so, or defaulted or implicit where those it calls are */
    bool has_constexpr_default_constructor() const;
    /* [except.spec]/8: neither its destructor nor one of a subobject has a
       noexcept-specifier, so that none throws (once it is complete) */
    bool has_nothrow_destruction() const;
    bool is_literal() const;
    /* [temp.param]/7: its bases and members are public, not mutable and of
       structural types: it is one too when it is a literal type */
    bool is_structural() const;
    /* [class.virtual]/1: "A class that declares or inherits a virtual
       function is called a polymorphic class" */
    bool is_polymorphic() const;
    /* [class.abstract]/4: an abstract class (once it is complete) */
    bool is_abstract() const;
    /* [class.dtor]/13: its virtual destructor's first slot, of a declared
       one or of the implicit one a base's makes virtual (once it is
       complete) */
    Optional<uint32_t> virtual_destructor_slot() const;
    /* [class.pre]/5: marked with the class-virt-specifier final */
    bool is_final() const;
    /* [ext:gnu_zero_length_array]: it ends in a flexible array member */
    bool has_flexible_array_member() const;
    /* [dcl.init]/7: a const object of it may be default-initialized */
    bool is_const_default_constructible() const;
    bool has_default_constructor_template() const;
    /* [abi:vtable-components]: the virtual function pointers its virtual
       table has */
    uint32_t vtable_functions() const;
    /* [abi:class-types]: its primary base class, whose virtual table
       pointer is its own: the first non-virtual dynamic base, or a nearly
       empty virtual one */
    Optional<Class> primary_base() const;
    bool primary_base_is_virtual() const;
    /* [class.temporary]/3 ([abi:non-trivial-parameters]): not trivial for the
       purposes of calls: passed and returned through memory; none: its
       copy and move members were not looked at */
    Optional<bool> is_nontrivial_for_calls() const;
    /* it has a non-trivial copy or move constructor or destructor, or no copy
       or move constructor that is not deleted, however it is passed (none:
       not known) */
    Optional<bool> is_nontrivially_copied() const;
    /* ... a non-trivial copy or move assignment operator, once
       copies_declared() */
    bool has_nontrivial_assignment() const;
    /* [abi:class-types]: its data size (dsize: its size less tail padding
       another class may reuse; its size when a POD for layout) */
    uint64_t data_size() const;
    /* [abi:class-types]: "POD for the purpose of layout" */
    bool is_pod_for_layout() const;
    /* [class.prop]/9 ([meta.unary.prop] is_empty): no non-static data
       member, and only empty base classes */
    bool is_empty() const;
    bool has_overlapping_members() const;
    /* [class.union]: how many union objects one of it has, itself, its
       bases' and its members' (constant evaluation keeps the active member
       of each) */
    uint32_t union_objects() const;
    /* [class.union.anon]/1: "it defines an unnamed type and an unnamed
       object of that type called an anonymous union object" (or an
       anonymous struct's, [impl.clang]): the non-static data
       member or variable that is; none for another class */
    Optional<Declaration> anonymous_object() const;
    /* the class whose member a member of it is by name: itself, or, of an
       anonymous union that is a member, the enclosing class; the offset of
       an object of it in one of that class */
    Class enclosing_named() const;
    uint64_t offset_in_named() const;
    /* [class.union.anon]/1: it is the anonymous union (or struct) `object`,
       declared after it */
    void become_anonymous(Context &context, Declaration object) const;
    /* [abi:class-types]: its size and alignment in bytes once complete;
       0 for one the model cannot lay out */
    uint64_t size() const;
    uint32_t alignment() const;
    /* ... without what its own alignment-specifiers ask for */
    uint32_t natural_alignment() const;
    /* [abi:class-types]: nvsize and nvalign: what it takes as a base class
       subobject, its virtual bases being the most derived class's */
    uint64_t nonvirtual_size() const;
    uint32_t nonvirtual_alignment() const;
    /* [abi:class-types]: the size of the largest empty class subobject in it,
       itself included (once laid out), 0 of none */
    uint32_t largest_empty() const;
    bool holds_empty() const
    {
        return largest_empty() != 0;
    }
    /* [abi:class-types]: its layout recorded once ClassLayout has placed
       its subobjects (context/class.cpp) */
    void record_layout(Context &context, const LaidOutClass &laid_out);
    /* ... a POD for the purpose of layout: no other class uses the bytes
       after its data */
    void keep_tail_padding(Context &context);
    /* ... what the language says of it, once it is complete */
    void record_properties(Context &context, const ClassProperties &found);
    /* is_aggregate before C++20 (rules/class/class-completion.cpp) */
    void mark_aggregate_despite_constructors(Context &context);
    void instantiate_from(Context &context, Class pattern,
                          Optional<Specialization> arguments);
    /* [temp.expl.spec]/5: the class-key of an explicit specialization's
       definition, of a class named before it */
    void defined_with(Context &context, ClassKey key);
    /* [temp.dep.type]: a pattern's dependent bases, one run */
    void
    add_dependent_bases(Context &context,
                        const ScratchFrame<DependentBaseRecord> &bases) const;

  private:
    /* its record, to change in place (context/class.cpp) */
    auto &mutable_record(Context &context);
    /* its record, read (storage/model.cpp, where its queries are) */
    inline const auto &record() const;
};

/* [class.derived]/2: a direct base class of a class, as its base-clause
   names it, and where the class's layout put it */
struct BaseClass {
    Class base;
    Location where;
    MemberAccess access{};
    /* [class.mi]/4: a virtual base class (its offset is in the class's
       virtual_bases(), not here) */
    bool virtual_ = false;
    uint64_t offset = 0;
    /* [abi:class-types], Microsoft's: of a class's virtual base: the four
       bytes before it (vtordisp) are how far it is from where its virtual
       functions expect it, while the object is constructed or destroyed */
    bool construction_displacement = false;
    /* (its record: for the context's placement alone) */
    BaseIndex record;
    /* [abi:class-types]: its offset in the derived class, placed there
       (context/class.cpp) */
    void place(Context &context, uint64_t at) const;
    void displace_construction(Context &context) const;
};

/* the virtual bases of `c` in the order its complete object constructor
   initializes them ([class.base.init]/13.1) */
void construction_order(Class c, OwnedArray<Class> &out);

/* [class.mem]/3: a non-static data member */
/* [dcl.pre]/6: a static_assert kept in a class template: its condition and
   its declaration's syntax node */
struct MemberAssertion {
    Expression condition;
    uint32_t written = 0;
};

/* [namespace.udecl]/1: a class template's `using typename_opt Q::name` */
struct BaseUsing {
    /* the class Q names, a dependent type or one known in the template */
    Type qualifier;
    /* /20: with the keyword typename: the name is a typedef-name's */
    bool typename_ = false;
    /* /16: it names Q's constructors ([class.inhctor.init]) */
    bool constructors = false;
    /* the base was known: what it introduces is in the scope already */
    bool resolved = false;
    /* [ext:clang_using_declarator_attributes] using_if_exists */
    bool if_exists = false;
};

/* [temp.friend], [temp.inst]/3: a class template's friend declaration that
   names what its arguments decide, made again in each specialization */
struct DependentFriend {
    /* `friend T;`: the class it designates, if a class, is a friend */
    Optional<Type> type;
    /* else a function: a declaration of no scope with the friend's name,
       type and parameters as written */
    Optional<Function> pattern;
    /* named by a qualified-id: the dependent class, or else `region` */
    Optional<Type> qualifier;
    Optional<Scope> region;
    bool qualified = false;
    /* the declarator-id's name: its token or node */
    uint32_t written = 0;
    bool written_token = false;
    /* a template-id's explicit arguments, read by friend_argument */
    uint32_t arguments = 0;
    bool inline_ = false;
};

class DataMember : public Declaration
{
    SEMA_HANDLE_OPTIONAL(DataMember)
    DataMember(const Storage &storage, DeclarationIndex record)
        : Declaration(storage, record)
    {
    }
    Type type() const;
    /* [abi:class-types]: its offset in bytes in its class, once the class
       is complete */
    uint64_t offset() const;
    /* [dcl.stc]/8: declared mutable */
    bool is_mutable() const;
    /* [class.bit]/1: a bit-field's width in bits (0: not a bit-field);
       [abi:class-types]: its bits begin `bit_shift()` bits into the unit
       of its type at offset() (little-endian: from the least significant
       bit) */
    uint32_t bit_width() const;
    /* ... with "the extra bits" of one wider than its type, which are
       padding bits ([class.bit]/1) */
    uint32_t declared_bit_width() const;
    uint8_t bit_shift() const;
    /* [class.union.anon]/1: the anonymous union (or struct) it is the object
       of */
    Optional<Class> anonymous_class() const;
    /* [intro.object]/7: "a non-static data member of class type declared
       with the no_unique_address attribute" is potentially-overlapping:
       others may lie in its tail padding, or in all of an empty one */
    bool is_overlapping() const;
    void mark_overlapping(Context &context) const;
    /* [ext:gnu_attributes]: a bit-field of a packed class, packed or aligned
       itself, or under #pragma pack: at any bit, so that its bits may be in more
       bytes than its type's; offset() is its first byte then */
    bool is_packed_bit_field() const;
    /* [class.dtor]/14: a destructor destroys the "non-variant" members:
       nothing of an anonymous union */
    bool is_anonymous_union() const;
    /* [class.union.anon]/4: it, or a member of the anonymous union or struct it
       is, has a default member initializer */
    bool has_variant_initializer() const;
    /* [class.mem]/10: its default member initializer, once analysed; of a
       specialization's member its template's until it is made ([temp.inst]/3),
       which may be analysed later than the specialization is defined */
    Optional<Expression> default_initializer() const;
    /* ... as `constructor` (none: the implicit default constructor) uses
       it, its source location builtins naming the constructor */
    Optional<Expression> initializer_in(Optional<Function> constructor) const;
    void bind_initializer(Context &context,
                          Optional<DeclarationIndex> constructor,
                          Expression value) const;
    /* [class.mem]/10: one is written, analysed or not */
    bool has_default_initializer() const;
    /* [temp.inst]/3: of a specialization's member, whether it is still its
       template's (Used), made when an initialization first uses it
       (TemplateRules::member_initializer) */
    Instantiation initializer_instantiation() const;
    /* [dcl.array]/1: its type with every array bound taken off: what each
       of its elements is (its type itself when not an array) */
    Type element_type() const;
    /* [abi:class-types] "POD for the purpose of layout": what the member
       contributes: its elements' class is one, or they are of no class */
    bool is_pod_for_layout() const;
    /* [abi:class-types]: placed by its class's layout at byte `at`
       (context/class.cpp); a bit-field in the unit of its type at `unit`,
       its bits `shift` bits into it */
    void place(Context &context, uint64_t at);
    void place_bit_field(Context &context, uint64_t unit, uint8_t shift);

  private:
    /* its record, to change in place (context/class.cpp) */
    auto &mutable_record(Context &context);
    /* its record, read (storage/model.cpp, where its queries are) */
    const auto &record() const;
};

/* [ext:microsoft_declspec]: `T x` or `T x[]` declared
   __declspec(property(get = g, put = p)): a use of x is a call of g or p */
class Property : public Declaration
{
    SEMA_HANDLE_OPTIONAL(Property)
    Property(const Storage &storage, DeclarationIndex record)
        : Declaration(storage, record)
    {
    }
    /* the type declared (the elements', of `x[]`) */
    Type type() const;
    /* the accessors' names (none: not given) */
    Optional<Name> getter() const;
    Optional<Name> setter() const;

  private:
    const auto &record() const;
};

/* [class.bit]/1: the bit-field an lvalue designates: a class member
   access of one, or an assignment to one ([expr.ass]/1: "The result in all
   cases is a bit-field if the left operand is a bit-field") */
Optional<DataMember> designated_bit_field(Expression lvalue);
/* [expr.cond]/5: the glvalue is a bit-field: of a conditional, when either
   operand is, which has no one field */
bool designates_bit_field(Expression glvalue);

/* [ext:gnu_vector_size]: the glvalue designates a lane, which no reference
   is bound to */
bool designates_lane(Expression glvalue);

} // namespace cplusplus::sema
