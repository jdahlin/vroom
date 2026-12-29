/*
 * sema2-model-test.cpp: the checks of sema2's storage that only a failing
 * program reaches (doc/PLAN-sema2.md, "How the code reads"): an index run
 * past the last position, which would wrap to none, and a scope walked
 * from another scope's member, a pointer to another storage's class.  Each case runs under a job's jump buffer,
 * so the internal error VBUG reports comes back here; no record is
 * allocated to reach the end of a table's positions.  ctest sema2-model-test.
 */
#include "port/intern.h"
#include <array>
#include <bit>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>

#include "common/fail.h"
#include "../../frontend/cplusplus/sema2/context/analysed.h"
#include "../../frontend/cplusplus/sema2/context/restore.h"
#include "../../frontend/cplusplus/sema2/model/lookup.h"
#include "../../frontend/cplusplus/sema2/storage/storage.h"
#include "../../frontend/cplusplus/sema2/context/context.h"
#include "../../frontend/cplusplus/sema2/context/expression-nodes.h"
#include "frontend/cplusplus/cplusplus.h"
#include "frontend/cplusplus/owned.h"
#include "frontend/cplusplus/parse.h"
#include "frontend/pp/pp.h"
#include <string.h>

namespace cplusplus::sema2
{
namespace
{

/* whether calling `body` on `fixture` ends in an internal error.  VBUG
   leaves through a longjmp, which runs no destructor ([csetjmp.syn]/2:
   undefined behaviour if one would run): the fixture is the caller's, made
   before the jump buffer, and a body owns nothing with a destructor */
template <typename Fixture> bool fails(Fixture &fixture, void (*body)(Fixture &))
{
    jmp_buf jb;
    if (setjmp(jb)) {
        common::job_jb = nullptr;
        common::job_fail_fd = 2;
        return common::job_failure_status() == common::internal_error_status;
    }
    common::job_jb = &jb;
    /* the expected error, unprinted */
    common::job_fail_fd = -1;
    body(fixture);
    common::job_jb = nullptr;
    common::job_fail_fd = 2;
    return false;
}

/* (a body that needs no fixture) */
struct Nothing {
};

/* in an ASan build a small array has no spare room, asked for or not, so
   that a reference kept across an append is reported (OwnedArray::grow) */
void small_array_growth(Nothing &)
{
    cplusplus::OwnedArray<int> array;
    for (int i = 0; i < 4; i++) {
        array.start_with_room(4);
        array.append(i);
        if constexpr (VCC_ASAN)
            VCHECK(array.room() == array.size());
        else
            VCHECK(array.room() == 4);
    }
}

/* the first index of an empty table, and the last that is not none */
ParameterIndex first()
{
    Table<ParameterIndex, int> table;
    return table.next();
}
ParameterIndex last()
{
    return first().after(UINT32_MAX - 1);
}

void past_the_last_from_first(Nothing &)
{
    (void)first().after(UINT32_MAX);
}
void one_past_the_last(Nothing &)
{
    (void)last().after(1);
}
/* unchecked, this one wraps to a valid-looking index (position 0) */
void two_past_the_last(Nothing &)
{
    (void)last().after(2);
}
void last_itself(Nothing &)
{
    (void)first().after(UINT32_MAX - 1);
    (void)last().after(0);
}

/* two block scopes, a variable declared in the first */
struct TwoScopes {
    Storage storage;
    ScopeIndex a, b;
    DeclarationIndex declared;
    TwoScopes()
    {
        a = storage.scopes.append({.kind = ScopeKind::Block});
        b = storage.scopes.append({.kind = ScopeKind::Block});
        /* a record with no name or place (only the context makes those):
           its bytes zero, then the fields the walk reads */
        auto record = std::bit_cast<Storage::DeclarationRecord>(
            std::array<unsigned char, sizeof(Storage::DeclarationRecord)>{});
        record.detail =
            DeclarationDetail::variable(storage.variables.append({}));
        record.scope = a;
        declared = storage.declarations.append(record);
        storage.scopes[a].first = declared;
        storage.scopes[a].last = declared;
    }
};

void members_after_another_scopes_member(TwoScopes &two)
{
    (void)Scope(two.storage, two.b)
        .members_after(Declaration(two.storage, two.declared));
}
void members_after_its_own_member(TwoScopes &two)
{
    Scope a(two.storage, two.a);
    int after = 0;
    for (Declaration d : a.members_after(Declaration(two.storage, two.declared))) {
        (void)d;
        after++;
    }
    int all = 0;
    for (Declaration d : a.members_after(none_value)) {
        (void)d;
        all++;
    }
    VCHECK(after == 0 && all == 1);
}

/* [enum.udecl]/2: enum class E { a }; namespace N { using enum E; } and
   a block with the same using-enum-declaration: the enumerator in E's
   scope, a using-declaration's record for it in N's and the block's */
struct UsingEnumerator {
    Storage storage;
    ScopeIndex n, e, block;
    DeclarationIndex enumerator, in_n, in_block;
    Name name{7};
    DeclarationIndex declare(ScopeIndex scope, DeclarationDetail detail)
    {
        auto record = std::bit_cast<Storage::DeclarationRecord>(
            std::array<unsigned char, sizeof(Storage::DeclarationRecord)>{});
        record.name = name;
        record.detail = detail;
        record.scope = scope;
        DeclarationIndex made = storage.declarations.append(record);
        storage.add_first_name(scope, name, made);
        return made;
    }
    UsingEnumerator()
    {
        n = storage.scopes.append({.kind = ScopeKind::Namespace});
        e = storage.scopes.append({.kind = ScopeKind::Enumeration});
        block = storage.scopes.append({.kind = ScopeKind::Block});
        enumerator = declare(
            e, DeclarationDetail::enumerator(storage.enumerators.append({})));
        in_n = declare(n, DeclarationDetail::using_target(enumerator));
        in_block = declare(block, DeclarationDetail::using_target(enumerator));
    }
};

/* a lookup in N or the block stops there: its introduction is that
   scope's using-declaration, its target E's enumerator; find() is the
   target alone, and in E the enumerator introduces itself */
void lookup_introduction_and_target(UsingEnumerator &u)
{
    Declaration target(u.storage, u.enumerator);
    for (ScopeIndex where : {u.n, u.block}) {
        Scope scope(u.storage, where);
        auto introduced = scope.introduction(u.name);
        VCHECK(introduced && introduced->kind() == DeclarationKind::Using);
        LookupEntry entry(*introduced);
        VCHECK(entry.is_using() && entry.scope() == scope);
        VCHECK(entry.target() == target);
        VCHECK(scope.find(u.name) == target);
    }
    VCHECK(!(LookupEntry(*Scope(u.storage, u.n).introduction(u.name))
                 .introduction() ==
             *Scope(u.storage, u.block).introduction(u.name)));
    LookupEntry own(*Scope(u.storage, u.e).introduction(u.name));
    VCHECK(!own.is_using() && own.introduction() == target &&
           own.target() == target && own.scope() == Scope(u.storage, u.e));
}

/* a declaration's record read as its own kind's, and as another's */
void detail_read_as_its_kind(TwoScopes &two)
{
    DeclarationDetail d = two.storage.declarations[two.declared].detail;
    VCHECK(d.kind() == DeclarationKind::Variable);
    (void)d.variable_record();
    VCHECK(Declaration(two.storage, two.declared).as_variable());
    VCHECK(!Declaration(two.storage, two.declared).as_function());
}
void detail_read_as_another_kind(TwoScopes &two)
{
    (void)two.storage.declarations[two.declared].detail.function_record();
}

/* a class, the first declaration of its storage */
struct OneClass {
    Storage storage;
    DeclarationIndex declared;
    OneClass()
    {
        auto record = std::bit_cast<Storage::DeclarationRecord>(
            std::array<unsigned char, sizeof(Storage::DeclarationRecord)>{});
        record.detail =
            DeclarationDetail::class_type(storage.classes.append(Storage::ClassRecord{}));
        declared = storage.declarations.append(record);
    }
    Type type() const
    {
        return Type::of_class(Declaration(storage, declared));
    }
};

/* [basic.types]: a type is its storage's: the classes in the same slot of
   two storages are two types; one class bound twice is one; fundamental
   types need no storage */
void class_identity(OneClass &x, OneClass &y)
{
    VCHECK(!(x.type() == y.type()));
    VCHECK(!(*x.type().as_class() == *y.type().as_class()));
    VCHECK(x.type() == x.type());
    VCHECK(x.type() == Type::bound(x.storage, x.type().stored()));
    Type int_ = Type::fundamental(FundamentalType::Int);
    VCHECK(int_ == Type::fundamental(FundamentalType::Int));
    VCHECK(int_ == Type::bound(x.storage, int_.stored()));
    VCHECK(!(int_ == Type::fundamental(FundamentalType::Void)));
    VCHECK(!(int_ == x.type()));
}

/* [dcl.ptr]/1, [basic.types]: "pointer to T" is one type per T: made
   twice from the same parts it is the same record, so the same type;
   from other parts, another; a class of another storage is another T
   though its declaration has the same index */
void pointer_identity(OneClass &x, OneClass &y)
{
    Type int_ = Type::fundamental(FundamentalType::Int);
    Type void_ = Type::fundamental(FundamentalType::Void);
    Type p = Type::pointer_to(x.storage, int_);
    VCHECK(p == Type::pointer_to(x.storage, int_));
    VCHECK(!(p == Type::pointer_to(x.storage, void_)));
    VCHECK(!(p == int_));
    Type pp = Type::pointer_to(x.storage, p);
    VCHECK(!(pp == p));
    VCHECK(pp == Type::pointer_to(x.storage, Type::pointer_to(x.storage, int_)));
    /* int*, void*, int** */
    VCHECK(x.storage.compound_types.size() == 3);
    /* the same records in y first, so the class pointers share a slot */
    (void)Type::pointer_to(y.storage, Type::pointer_to(y.storage, int_));
    (void)Type::pointer_to(y.storage, void_);
    Type to_x = Type::pointer_to(x.storage, x.type());
    Type to_y = Type::pointer_to(y.storage, y.type());
    VCHECK(to_x.stored() == to_y.stored());
    VCHECK(!(to_x == to_y));
    /* the projection: a pointer's pointee, and none of another form */
    VCHECK(pp.as_pointer()->pointee() == p);
    VCHECK(p.as_pointer()->pointee() == int_);
    VCHECK(*to_x.as_pointer()->pointee().as_class() == *x.type().as_class());
    VCHECK(!int_.as_pointer() && !x.type().as_pointer());
    VCHECK(!p.as_class() && p.form() == TypeForm::Compound);
    VCHECK(p.fundamental_type() == FundamentalType::None);
    VCHECK(p.is_complete() && !p.is_int() && !p.is_void());
}

/* [basic.type.qualifier]/1: cv-qualifiers at the level they qualify:
   const int is not int, a typedef's const added again is one const,
   `const int *` (a pointer to const int) is not `int *const` (a const
   pointer to int), and qualifying makes no record */
void qualified_identity(OneClass &x)
{
    Type int_ = Type::fundamental(FundamentalType::Int);
    CvQualifiers c{.const_ = true};
    CvQualifiers v{.volatile_ = true};
    Type const_int = int_.qualified(c);
    VCHECK(!(const_int == int_));
    VCHECK(const_int.unqualified() == int_);
    VCHECK(const_int.qualified(c) == const_int);
    VCHECK(const_int.qualified(v) == int_.qualified(v).qualified(c));
    VCHECK(const_int.is_const() && !const_int.is_volatile());
    VCHECK(const_int.is_int() && const_int.is_integral());
    uint32_t before = x.storage.compound_types.size();
    Type to_const = Type::pointer_to(x.storage, const_int);
    Type const_pointer = Type::pointer_to(x.storage, int_).qualified(c);
    VCHECK(!(to_const == const_pointer));
    VCHECK(!to_const.is_const() && const_pointer.is_const());
    VCHECK(to_const.as_pointer()->pointee().is_const());
    VCHECK(!const_pointer.as_pointer()->pointee().is_const());
    VCHECK(const_pointer.unqualified() == Type::pointer_to(x.storage, int_));
    /* int* was made before: const int* is the one new record */
    VCHECK(x.storage.compound_types.size() == before + 1);
    Type const_class = x.type().qualified(c);
    VCHECK(!(const_class == x.type()) && const_class.as_class());
}

/* [dcl.ref]/2: lvalue and rvalue references are distinct types;
   [dcl.ref]/6: a reference to a reference collapses, to an lvalue
   reference if either is one, and the cv of the inner is ignored */
void reference_identity(OneClass &x)
{
    Type int_ = Type::fundamental(FundamentalType::Int);
    Type lref = Type::reference_to(x.storage, int_, true);
    Type rref = Type::reference_to(x.storage, int_, false);
    VCHECK(lref == Type::reference_to(x.storage, int_, true));
    VCHECK(!(lref == rref));
    VCHECK(lref.as_reference()->is_lvalue());
    VCHECK(!rref.as_reference()->is_lvalue());
    VCHECK(rref.as_reference()->referred() == int_);
    VCHECK(!lref.as_pointer() && !Type::pointer_to(x.storage, int_)
                                      .as_reference());
    VCHECK(!int_.as_reference());
    /* & &, & &&, && & collapse to &; && && to && */
    VCHECK(Type::reference_to(x.storage, lref, true) == lref);
    VCHECK(Type::reference_to(x.storage, lref, false) == lref);
    VCHECK(Type::reference_to(x.storage, rref, true) == lref);
    VCHECK(Type::reference_to(x.storage, rref, false) == rref);
    CvQualifiers c{.const_ = true};
    VCHECK(Type::reference_to(x.storage, lref.qualified(c), false) == lref);
    VCHECK(Type::reference_to(x.storage, rref.qualified(c), true) == lref);
    /* a reference to const int is its own type */
    Type to_const = Type::reference_to(x.storage, int_.qualified(c), true);
    VCHECK(!(to_const == lref));
    VCHECK(to_const.as_reference()->referred().is_const());
}

/* [dcl.array]/1, /4: arrays by element and bound, of unknown bound a
   type of its own; [basic.type.qualifier]/3: an array's cv is its
   elements'; [basic.types]/5: which arrays are complete */
void array_identity(OneClass &x)
{
    Type int_ = Type::fundamental(FundamentalType::Int);
    Type two = Type::array_of(x.storage, int_, 2);
    VCHECK(two == Type::array_of(x.storage, int_, 2));
    VCHECK(!(two == Type::array_of(x.storage, int_, 3)));
    Type unknown = Type::array_of_unknown_bound(x.storage, int_);
    VCHECK(!(two == unknown));
    VCHECK(two.as_array()->has_bound() && two.as_array()->bound() == 2);
    VCHECK(!unknown.as_array()->has_bound());
    VCHECK(unknown.as_array()->element() == int_);
    VCHECK(!two.as_pointer() && !two.as_reference() && !int_.as_array());
    /* int[2][3]: an array of 2 arrays of 3 int */
    Type matrix = Type::array_of(x.storage, Type::array_of(x.storage, int_, 3), 2);
    VCHECK(matrix.as_array()->element().as_array()->bound() == 3);
    CvQualifiers c{.const_ = true};
    Type const_two = Type::qualified_in(x.storage, two, c);
    VCHECK(const_two ==
           Type::array_of(x.storage, int_.qualified(c), 2));
    VCHECK(const_two.is_const() && !two.is_const());
    VCHECK(Type::qualified_in(x.storage, matrix, c).is_const());
    VCHECK(two.is_complete() && !unknown.is_complete());
    VCHECK(!Type::array_of(x.storage, x.type(), 2).is_complete());
}

/* [dcl.fct]/1: function types by return type, parameter-type-list and
   ellipsis; a shared tail of the list interns once */
void function_identity(OneClass &x)
{
    Type int_ = Type::fundamental(FundamentalType::Int);
    Type void_ = Type::fundamental(FundamentalType::Void);
    Type pointer = Type::pointer_to(x.storage, int_);
    CheckedSpan<const Type> none;
    std::array<Type, 1> one_types = {int_};
    CheckedSpan<const Type> one(one_types.data(), one_types.size());
    std::array<Type, 2> two_types = {pointer, int_};
    CheckedSpan<const Type> two(two_types.data(), two_types.size());
    std::array<Type, 2> swapped_types = {int_, pointer};
    CheckedSpan<const Type> swapped(swapped_types.data(), swapped_types.size());
    Type f = Type::function_of(x.storage, int_, two);
    VCHECK(f == Type::function_of(x.storage, int_, two));
    VCHECK(!(f == Type::function_of(x.storage, void_, two)));
    VCHECK(!(f == Type::function_of(x.storage, int_, two, FunctionQualifiers{.variadic = true})));
    VCHECK(!(f == Type::function_of(x.storage, int_, swapped)));
    VCHECK(!(f == Type::function_of(x.storage, int_, one)));
    VCHECK(!(Type::function_of(x.storage, int_, none) ==
             Type::function_of(x.storage, int_, none, FunctionQualifiers{.variadic = true})));
    /* (int*, int) ends in the (int) of `one`: the same last link */
    uint32_t before = x.storage.compound_types.size();
    (void)Type::function_of(x.storage, void_, one);
    VCHECK(x.storage.compound_types.size() == before + 1);
    auto view = f.as_function_type();
    VCHECK(view && view->return_type() == int_ && !view->is_variadic());
    auto read = view->parameter_types().begin();
    VCHECK(*read == pointer);
    ++read;
    VCHECK(*read == int_);
    ++read;
    VCHECK(read == view->parameter_types().end());
    VCHECK(!int_.as_function_type() && !pointer.as_function_type());
    VCHECK(!f.as_pointer() && !f.as_array() && !f.as_reference());
    VCHECK(Type::pointer_to(x.storage, f).as_pointer()->pointee() == f);
}

/* [basic.fundamental]/11, /12, [basic.types]/9: each fundamental
   type's category */
constexpr bool fundamental_categories()
{
    struct Row {
        FundamentalType type;
        bool integral, floating_point, scalar;
    };
    constexpr std::array rows{
        Row{FundamentalType::Bool, true, false, true},
        Row{FundamentalType::Char, true, false, true},
        Row{FundamentalType::WcharT, true, false, true},
        Row{FundamentalType::Char8T, true, false, true},
        Row{FundamentalType::UnsignedLongLongInt, true, false, true},
        Row{FundamentalType::Int128, true, false, true},
        Row{FundamentalType::BitPreciseInt, true, false, true},
        Row{FundamentalType::Float, false, true, true},
        Row{FundamentalType::LongDouble, false, true, true},
        Row{FundamentalType::Float16, false, true, true},
        Row{FundamentalType::StdNullptrT, false, false, true},
        Row{FundamentalType::Void, false, false, false},
        Row{FundamentalType::BuiltinVaList, false, false, false},
    };
    for (Row row : rows) {
        Type t = Type::fundamental(row.type).qualified({.volatile_ = true});
        VCHECK(t.is_integral() == row.integral);
        VCHECK(t.is_floating_point() == row.floating_point);
        VCHECK(t.is_arithmetic() == (row.integral || row.floating_point));
        VCHECK(t.is_scalar() == row.scalar);
    }
    return true;
}
static_assert(fundamental_categories());

void classification(OneClass &x)
{
    Type pointer =
        Type::pointer_to(x.storage, Type::fundamental(FundamentalType::Void));
    VCHECK(pointer.is_scalar() && !pointer.is_arithmetic());
    VCHECK(!x.type().is_scalar() && !x.type().is_integral());
}

/* [dcl.enum]/1: three enumerations of one storage, two of base int and
   one of base bool */
struct ThreeEnumerations {
    Storage storage;
    DeclarationIndex e, f, b;
    DeclarationIndex declare()
    {
        auto record = std::bit_cast<Storage::DeclarationRecord>(
            std::array<unsigned char, sizeof(Storage::DeclarationRecord)>{});
        record.detail =
            DeclarationDetail::enumeration(storage.enumerations.append({}));
        return storage.declarations.append(record);
    }
    ThreeEnumerations() : e(declare()), f(declare()), b(declare()) {}
    Type type(DeclarationIndex declared, FundamentalType base) const
    {
        return Type::bound(storage,
                           StoredType::of_enumeration(declared, base));
    }
};

/* [basic.types]/9, [basic.compound]/1, [dcl.enum]/8: an enumeration is a
   scalar, compound type, neither fundamental nor integral, another type
   than its underlying type and than another enumeration of the same base,
   whose values are its underlying type's (representation(), which
   fundamental_type() is not) */
void enumeration_categories(ThreeEnumerations &three)
{
    Type int_ = Type::fundamental(FundamentalType::Int);
    Type e = three.type(three.e, FundamentalType::Int);
    Type f = three.type(three.f, FundamentalType::Int);
    Type b = three.type(three.b, FundamentalType::Bool);
    for (Type t : {e, e.qualified({.const_ = true}), b}) {
        VCHECK(t.is_enumeration() && t.is_scalar());
        VCHECK(t.form() != TypeForm::Fundamental);
        VCHECK(!t.is_integral() && !t.is_arithmetic());
        VCHECK(t.fundamental_type() == FundamentalType::None);
    }
    VCHECK(e.representation() == FundamentalType::Int);
    VCHECK(e.qualified({.const_ = true}).representation() ==
           FundamentalType::Int);
    VCHECK(b.representation() == FundamentalType::Bool);
    VCHECK(!(e == f) && !(e == int_) && !(e == b));
    VCHECK(e == three.type(three.e, FundamentalType::Int));
    VCHECK(int_.representation() == FundamentalType::Int);
}

/* two classes, one per storage */
struct TwoClasses {
    OneClass x, y;
};

/* the record holds its pointee as its own storage's: a class of another
   storage is refused, not stored as a declaration of this one */
void pointer_to_another_storages_class(TwoClasses &two)
{
    (void)Type::pointer_to(two.x.storage, two.y.type());
}
void pointer_to_its_own_storages_class(TwoClasses &two)
{
    (void)Type::pointer_to(two.x.storage, two.x.type());
}

/* identity across the index's growth: 3000 levels of pointer, made twice,
   are 3000 records, each found again after the rehashes */
struct Empty {
    Storage storage;
};
void pointer_chain(Empty &empty)
{
    Storage &storage = empty.storage;
    constexpr uint32_t depth = 3000;
    Type made = Type::fundamental(FundamentalType::Int);
    for (uint32_t i = 0; i < depth; i++)
        made = Type::pointer_to(storage, made);
    Type again = Type::fundamental(FundamentalType::Int);
    for (uint32_t i = 0; i < depth; i++)
        again = Type::pointer_to(storage, again);
    VCHECK(made == again);
    VCHECK(storage.compound_types.size() == depth);
    VCHECK(storage.compound_types.room() >= depth * 4 / 3);
    uint32_t levels = 0;
    for (Optional<PointerType> p = made.as_pointer(); p;
         p = p->pointee().as_pointer())
        levels++;
    VCHECK(levels == depth);
}

/* a record of zero bytes (only the context makes a Location) */
template <typename Record> Record zeroed()
{
    return std::bit_cast<Record>(std::array<unsigned char, sizeof(Record)>{});
}

/* a literal's value, stored in two halves, read whole */
struct OneLiteral {
    Storage storage;
    ExpressionIndex literal;
    OneLiteral()
    {
        auto record = zeroed<Storage::ExpressionRecord>();
        record.kind = ExpressionKind::Literal;
        record.payload.literal = {.low = 0x89abcdefU, .high = 0x01234567U};
        literal = storage.expressions.append(record);
    }
};
void literal_value_whole(OneLiteral &one)
{
    VCHECK(Expression(one.storage, one.literal).value().low == 0x0123456789abcdefULL);
}
/* a literal's payload read as a call's */
void literal_read_as_call(OneLiteral &one)
{
    (void)Expression(one.storage, one.literal).called();
}
/* [temp.inst]: each kind's operands in the one order of
   expression-shape.h, which rebuilding writes back: a leaf, fields
   alone, a list alone of none and of three, a field then a list (an
   indirect call), three fields (an assignment), a dependent member */
struct Operands {
    Storage storage;
    std::array<ExpressionIndex, 4> leaves{};
    ExpressionIndex binary, empty_call, call, indirect, assignment, member;
    Operands()
    {
        for (ExpressionIndex &leaf : leaves) {
            auto record = zeroed<Storage::ExpressionRecord>();
            record.kind = ExpressionKind::Literal;
            leaf = storage.expressions.append(record);
        }
        auto record = zeroed<Storage::ExpressionRecord>();
        record.kind = ExpressionKind::Binary;
        record.payload.binary = {.left = leaves[0], .right = leaves[1]};
        binary = storage.expressions.append(record);
        record = zeroed<Storage::ExpressionRecord>();
        record.kind = ExpressionKind::Call;
        empty_call = storage.expressions.append(record);
        Run<ExpressionIndex> three{.first = storage.expression_lists.next(),
                                   .count = 3};
        for (uint32_t i = 1; i < 4; i++)
            storage.expression_lists.append(leaves[i]);
        record.payload.call.arguments = three;
        call = storage.expressions.append(record);
        record = zeroed<Storage::ExpressionRecord>();
        record.kind = ExpressionKind::IndirectCall;
        record.payload.call_through = {.callee = leaves[0], .arguments = three};
        indirect = storage.expressions.append(record);
        record = zeroed<Storage::ExpressionRecord>();
        record.kind = ExpressionKind::Assignment;
        record.payload.assignment = {
            .object = leaves[2], .value = leaves[0], .operand = leaves[1]};
        assignment = storage.expressions.append(record);
        record = zeroed<Storage::ExpressionRecord>();
        record.kind = ExpressionKind::DependentMember;
        record.payload.member_name.object = leaves[3];
        member = storage.expressions.append(record);
    }
    /* `e`'s operands are `expected`, in order */
    bool reads(ExpressionIndex e, std::initializer_list<uint32_t> expected)
    {
        Expression made(storage, e);
        if (made.operand_count() != expected.size())
            return false;
        uint32_t i = 0;
        for (uint32_t leaf : expected)
            if (!(made.operand(i++) == Expression(storage, leaves[leaf])))
                return false;
        return true;
    }
};
void operands_in_order(Operands &o)
{
    VCHECK(o.reads(o.leaves[0], {}));
    VCHECK(o.reads(o.binary, {0, 1}));
    VCHECK(o.reads(o.empty_call, {}));
    VCHECK(o.reads(o.call, {1, 2, 3}));
    VCHECK(o.reads(o.indirect, {0, 1, 2, 3}));
    VCHECK(o.reads(o.assignment, {2, 1, 0}));
    VCHECK(o.reads(o.member, {3}));
}
/* past the last operand */
void operand_past_the_last(Operands &o)
{
    (void)Expression(o.storage, o.indirect).operand(4);
}
/* a compound statement's payload read as a return's operand */
struct OneCompound {
    Storage storage;
    StatementIndex compound;
    OneCompound()
    {
        auto record = zeroed<Storage::StatementRecord>();
        record.kind = StatementKind::Compound;
        record.payload.block.statements = {};
        compound = storage.statements.append(record);
    }
};
void compound_read_as_return(OneCompound &one)
{
    (void)Statement(one.storage, one.compound).operand();
}

int failures = 0;

/* [Analysed]: a failure keeps its reason through a pass up to another
   type; asking a value for its failure is an internal error */
constexpr Analysed<uint32_t> refused()
{
    return Failed{Failure::Unsupported};
}

constexpr Analysed<uint64_t> passed_up()
{
    auto inner = refused();
    if (!inner)
        return inner.failure();
    return uint64_t{*inner};
}

static_assert(passed_up().unsupported());
static_assert(Name(1) != Name(2));

/* Exercise both checked access paths through Analysed and Optional. */
constexpr Analysed<Type> integer = Type::fundamental(FundamentalType::Int);
static_assert(integer->is_int() && !integer->qualifiers().any());
constexpr Type qualified_integer =
    integer->qualified({.const_ = true}).qualified({.volatile_ = true});
static_assert(qualified_integer.is_const() && qualified_integer.is_volatile());
static_assert(qualified_integer != *integer);
static_assert(qualified_integer.unqualified() == *integer);
static_assert(qualified_integer.qualified({.const_ = true}) == qualified_integer);

void failure_kept_through_types(Nothing &)
{
    auto outer = passed_up();
    VCHECK(!outer && outer.unsupported() && !outer.diagnosed());
    Checked diagnosed = Failed{Failure::Diagnosed};
    VCHECK(diagnosed.diagnosed() && !diagnosed.unsupported());
}

void failure_of_a_value(Nothing &)
{
    Analysed<uint32_t> value = uint32_t{7};
    VCHECK(value && *value == 7 && !value.diagnosed());
    (void)value.failure();
}

/* [Restore]: nested, each puts back what it found, innermost first; a
   rule's early return out of a scope restores as its end does.  (Run
   outside fails(): a Restore has a destructor; a failed check ends the
   program, which fails the test too) */
uint32_t state = 1;

Checked inner_rule_fails()
{
    Restore<uint32_t> set(state, 3);
    VCHECK(state == 3);
    if (state == 3)
        return Failed{Failure::Diagnosed};
    return done;
}

void restored_in_order()
{
    {
        Restore<uint32_t> outer(state, 2);
        VCHECK(state == 2);
        auto failed = inner_rule_fails();
        VCHECK(!failed && state == 2);
        {
            Restore<uint32_t> kept(state);
            state = 9;
        }
        VCHECK(state == 2);
    }
    VCHECK(state == 1);
}

void expect(bool failed, bool expected, const char *name)
{
    if (failed == expected)
        return;
    if (failed)
        printf("FAIL %s: failed\n", name);
    else
        printf("FAIL %s: did not fail\n", name);
    failures++;
}

} // namespace
} // namespace cplusplus::sema2


namespace cplusplus::sema2
{
namespace
{

/* a parsed translation unit (`int f();`) whose tokens a context reads:
   enough for a Location; the declarations are made through the context */
struct ParsedUnit {
    DiagnosticOptions diag_opts;
    DiagnosticConsumer diagnostics{diag_opts};
    ImplementationDefinedBehavior behavior;
    SourceFiles files{behavior, diagnostics};
    PreprocessorOptions pp_opts;
    Preprocessor pp{files, pp_opts};
    TokenStream tokens{pp};
    SyntaxTree tree;
    DeclaredNames names;
    Parser parse{tokens, tree, names, diagnostics};
    /* (the preprocessor keeps a pointer to its options until closed) */
    pp::Opts opts{};
    pp::Context *source{};
    NodeIndex root;
    explicit ParsedUnit(const char *text = "int f();\n")
    {
        diagnostics.files = files;
        pp_opts.predefined_macros = false;
        opts.main_src = text;
        opts.main_len = strlen(text);
        opts.main = "<sema2-model-test>";
        opts.predef = "";
        opts.cxx = 20;
        source = pp::pp_open(&opts);
        VCHECK(source);
        tokens.read_c_preprocessor(*source);
        root = parse.translation_unit();
    }
    ~ParsedUnit()
    {
        pp::pp_close(source);
    }
    ParsedUnit(const ParsedUnit &) = delete;
    ParsedUnit &operator=(const ParsedUnit &) = delete;
};

/* (the test's units have no errors to show) */
class Unshown final : public DiagnosticSink
{
    void report(const Report &made) override
    {
        (void)made;
    }
};

/* two contexts over one unit, a function declared in the first */
struct TwoContexts {
    ParsedUnit unit;
    /* (the views read the unit's tree while the contexts exist) */
    SyntaxContext syntax{unit.tree, unit.tokens, unit.parse};
    SyntaxScope reading{syntax};
    Unshown unshown;
    Context first{unit.tokens, unshown};
    Context second{unit.tokens, unshown};
    Optional<Function> declared;
    /* (the second declares one too, at the same index: only the owner
       check, not a table's bounds, tells the two apart) */
    TwoContexts()
    {
        declared = declare(first, 1);
        (void)declare(second, 1);
    }
    Function declare(Context &context, uint32_t identifier)
    {
        return context.declare_function(
            context.location(SyntaxRef(root())), Name(identifier),
            Type::fundamental(FundamentalType::Int),
            context.parameters_start(), false, ConstexprKind::None, false);
    }
    NodeIndex root() const
    {
        return unit.root;
    }
};

/* a function's mutation is read back through its handle (and its
   neighbour's records are untouched) */
void function_mutations(TwoContexts &two)
{
    Function f = *two.declared;
    Function g = two.declare(two.first, 2);
    VCHECK(!f.is_inline() && !f.is_static_member() && !f.is_deleted());
    f.mark_inline(two.first);
    f.mark_static_member(two.first);
    f.mark_deleted(two.first);
    VCHECK(f.is_inline() && f.is_static_member() && f.is_deleted());
    VCHECK(f.is_defined());
    VCHECK(!g.is_inline() && !g.is_static_member() && !g.is_deleted());
}

/* a handle names its record by index, not by address: after the tables
   grow (thousands of declarations, each a record in several tables) it
   still reads and changes its own */
void mutation_after_growth(TwoContexts &two)
{
    Function f = two.declare(two.first, 3);
    for (uint32_t i = 0; i < 20000; i++)
        (void)two.declare(two.first, 100 + i);
    f.mark_inline(two.first);
    VCHECK(f.is_inline());
    VCHECK(f.name() == Name(3));
}

/* a context changes only its own storage's records: a function of the
   first changed through the second is an internal error */
void mutation_through_another_context(TwoContexts &two)
{
    Function f = *two.declared;
    f.mark_inline(two.second);
}
void mutation_through_its_own_context(TwoContexts &two)
{
    Function f = *two.declared;
    f.mark_static_member(two.first);
}

/* two contexts, each with an expression, a variable and a function at the
   same indices: the tables one keeps of its own take no handle of the
   other's */
struct TwoAnalyses {
    struct One {
        DiagnosticOptions options;
        DiagnosticConsumer diagnostics{options};
        ImplementationDefinedBehavior behavior;
        SourceFiles files{behavior, diagnostics};
        PreprocessorOptions preprocessing;
        Preprocessor preprocessor{files, preprocessing};
        TokenStream tokens{preprocessor};
        Unshown unshown;
        Context context{tokens, unshown};
        Optional<Expression> held;
        Optional<Variable> pattern, instance;
        Optional<Function> function;
        One()
        {
            auto at = std::bit_cast<Location>(TokenIndex{0});
            Type int_ = Type::fundamental(FundamentalType::Int);
            held = Expression(new (context) LiteralExpression(
                at, int_, uint64_t{1}, LiteralCategory::Initialized));
            function = context.declare_function(
                at, Name(0), int_, context.parameters_start(), false,
                ConstexprKind::None, false);
            pattern = context.declare_variable(at, Name(0), int_, {});
            instance = context.declare_variable(at, Name(0), int_, {});
        }
    };
    One a, b;
};

void own_initializer_check(TwoAnalyses &two)
{
    two.a.context.record_initializer_check(*two.a.held, *two.a.held);
    VCHECK(two.a.context.initializer_check(*two.a.held));
}
void record_of_anothers_initializer(TwoAnalyses &two)
{
    two.a.context.record_initializer_check(*two.b.held, *two.a.held);
}
void record_of_anothers_check(TwoAnalyses &two)
{
    two.a.context.record_initializer_check(*two.a.held, *two.b.held);
}
void anothers_initializer_asked(TwoAnalyses &two)
{
    (void)two.a.context.initializer_check(*two.b.held);
}
void record_of_anothers_pattern(TwoAnalyses &two)
{
    two.a.context.record_local_instance(*two.b.pattern, *two.a.instance);
}
void record_of_anothers_instance(TwoAnalyses &two)
{
    two.a.context.record_local_instance(*two.a.pattern, *two.b.instance);
}
void anothers_pattern_asked(TwoAnalyses &two)
{
    (void)two.a.context.local_instance(*two.b.pattern, *two.a.function);
}
void anothers_function_asked(TwoAnalyses &two)
{
    (void)two.a.context.local_instance(*two.a.pattern, *two.b.function);
}

} // namespace
} // namespace cplusplus::sema2

/* DeclaredNames::release: what the unit declared is forgotten, and the
   table is one to declare in again */
static void released_names_check()
{
    using cplusplus::DeclaredNames;
    using cplusplus::NameKind;
    uint32_t f = port::intern_cstr("released_f");
    uint32_t g = port::intern_cstr("released_g");
    cplusplus::OwnedObject<DeclaredNames> table;
    DeclaredNames &names = *table;
    names.declare(f, NameKind::Function);
    for (int i = 0; i < 40; i++) {
        names.enter(cplusplus::ScopeKind::Block);
        names.declare(g, NameKind::Other);
    }
    VCHECK(names.lookup_unqualified(f) == NameKind::Function);
    VCHECK(names.lookup_unqualified(g) == NameKind::Other);
    names.release();
    VCHECK(names.current() == DeclaredNames::global_namespace);
    VCHECK(names.lookup_unqualified(f) == NameKind::NotDeclared);
    VCHECK(names.lookup_unqualified(g) == NameKind::NotDeclared);
    names.declare(g, NameKind::Other);
    VCHECK(names.lookup_unqualified(g) == NameKind::Other);
    VCHECK(names.lookup_unqualified(f) == NameKind::NotDeclared);
}

/* SyntaxRelease: what was kept reads as it did, in a copy after the tree's
   own nodes; what the reader is past and did not keep is gone (the check's
   0xa5, of less than a page); what it has not reached is as it was */
static void released_syntax_check()
{
    using namespace cplusplus;
    sema2::ParsedUnit unit("int kept_one(int a, char b);\n"
                           "int dropped_one(long c);\n"
                           "int still_ahead(short d);\n");
    OwnedArray<NodeIndex> declarations;
    unit.tree.declarations(&declarations);
    VCHECK(declarations.size() == 3);
    OwnedBuffer kept_before, ahead_before, kept_after, ahead_after;
    unit.tree.dump(declarations[0], unit.tokens, kept_before.get());
    unit.tree.dump(declarations[2], unit.tokens, ahead_before.get());
    uint32_t own_nodes = unit.tree.size();
    SyntaxRelease release(unit.tree);
    release.check_reads();
    NodeIndex kept = release.keep(declarations[0]);
    VCHECK(kept.index() >= own_nodes);
    release.release_through(declarations[1]);
    unit.tree.dump(kept, unit.tokens, kept_after.get());
    unit.tree.dump(declarations[2], unit.tokens, ahead_after.get());
    VCHECK(kept_before.size() == kept_after.size() &&
           !memcmp(kept_before.data(), kept_after.data(), kept_before.size()));
    VCHECK(ahead_before.size() == ahead_after.size() &&
           !memcmp(ahead_before.data(), ahead_after.data(),
                   ahead_before.size()));
    for (uint32_t i = 0; i < 2; i++) {
        const SyntaxNode &gone = unit.tree[declarations[i]];
        VCHECK(static_cast<uint16_t>(gone.kind) == 0xa5a5);
        VCHECK(gone.child_count == 0xa5a5a5a5);
    }
    /* (node 0, what a view of an absent child reads, is never given back) */
    VCHECK(unit.tree[NodeIndex(0)].kind == SyntaxKind::Count);
}

int main()
{
    using namespace cplusplus::sema2;
    /* (on the heap: the unit and two storages are large) */
    cplusplus::OwnedObject<TwoContexts> contexts_object;
    TwoContexts &contexts = *contexts_object;
    expect(fails(contexts, function_mutations), false,
           "a function's mutations read back");
    expect(fails(contexts, mutation_after_growth), false,
           "a function changed after its tables grew");
    expect(fails(contexts, mutation_through_another_context), true,
           "a function changed through another context");
    expect(fails(contexts, mutation_through_its_own_context), false,
           "a function changed through its own context");
    Nothing nothing;
    expect(fails(nothing, small_array_growth), false,
           "a small array's room, asked for before its appends");
    TwoScopes two;
    OneLiteral literal;
    OneCompound compound;
    expect(fails(nothing, past_the_last_from_first), true,
           "first.after(UINT32_MAX)");
    expect(fails(nothing, one_past_the_last), true, "last.after(1)");
    expect(fails(nothing, two_past_the_last), true, "last.after(2)");
    expect(fails(nothing, last_itself), false, "first.after(UINT32_MAX - 1)");
    expect(fails(two, members_after_another_scopes_member), true,
           "members_after(another scope's member)");
    expect(fails(two, members_after_its_own_member), false,
           "members_after(its own member)");
    expect(fails(two, detail_read_as_its_kind), false,
           "a variable's detail read as a variable's");
    expect(fails(two, detail_read_as_another_kind), true,
           "a variable's detail read as a function's");
    UsingEnumerator using_enumerator;
    expect(fails(using_enumerator, lookup_introduction_and_target), false,
           "a using-declaration's introduction and target");
    ThreeEnumerations enumerations;
    expect(fails(enumerations, enumeration_categories), false,
           "an enumeration's category and representation");
    expect(fails(literal, literal_value_whole), false,
           "a literal's value, both halves");
    expect(fails(literal, literal_read_as_call), true,
           "a literal's payload read as a call's");
    Operands operands;
    expect(fails(operands, operands_in_order), false,
           "each kind's operands, in order");
    expect(fails(operands, operand_past_the_last), true,
           "an operand past the last");
    expect(fails(compound, compound_read_as_return), true,
           "a compound statement's payload read as an operand");
    expect(fails(nothing, failure_kept_through_types), false,
           "a refusal passed up stays a refusal");
    expect(fails(nothing, failure_of_a_value), true, "the failure of a value");
    restored_in_order();
    OneClass x;
    OneClass y;
    class_identity(x, y);
    pointer_identity(x, y);
    qualified_identity(x);
    reference_identity(x);
    array_identity(x);
    function_identity(x);
    classification(x);
    TwoClasses two_classes;
    expect(fails(two_classes, pointer_to_another_storages_class), true,
           "a pointer to another storage's class");
    expect(fails(two_classes, pointer_to_its_own_storages_class), false,
           "a pointer to its own storage's class");
    Empty empty;
    expect(fails(empty, pointer_chain), false,
           "3000 levels of pointer, made twice");
    cplusplus::OwnedObject<TwoAnalyses> analyses_object;
    TwoAnalyses &analyses = *analyses_object;
    expect(fails(analyses, own_initializer_check), false,
           "a context's own initializer check");
    expect(fails(analyses, record_of_anothers_initializer), true,
           "a check recorded of another context's initializer");
    expect(fails(analyses, record_of_anothers_check), true,
           "another context's expression kept as a check");
    expect(fails(analyses, anothers_initializer_asked), true,
           "the check of another context's initializer");
    expect(fails(analyses, record_of_anothers_pattern), true,
           "an instance recorded of another context's pattern");
    expect(fails(analyses, record_of_anothers_instance), true,
           "another context's variable recorded as an instance");
    expect(fails(analyses, anothers_pattern_asked), true,
           "the instance of another context's pattern");
    expect(fails(analyses, anothers_function_asked), true,
           "the instance in another context's function");
    released_names_check();
    released_syntax_check();
    printf("sema2-model-test: %d failures\n", failures);
    return failures != 0;
}
