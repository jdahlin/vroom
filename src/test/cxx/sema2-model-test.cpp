/*
 * sema2-model-test.cpp: the checks of sema2's storage that only a failing
 * program reaches (doc/PLAN-sema2.md, "How the code reads"): an index run
 * past the last position, which would wrap to none, and a scope walked
 * from another scope's member.  Each case runs under a job's jump buffer,
 * so the internal error VBUG reports comes back here; no record is
 * allocated to reach the end of a table's positions.  ctest sema2-model-test.
 */
#include <array>
#include <bit>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>

#include "common/fail.h"
#include "../../frontend/cplusplus/sema2/context/analysed.h"
#include "../../frontend/cplusplus/sema2/context/restore.h"
#include "../../frontend/cplusplus/sema2/storage/storage.h"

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
            DeclarationDetail::class_type(storage.classes.append({}));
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
    VCHECK(Expression(one.storage, one.literal).value() == 0x0123456789abcdefULL);
}
/* a literal's payload read as a call's */
void literal_read_as_call(OneLiteral &one)
{
    (void)Expression(one.storage, one.literal).called();
}
/* a compound statement's payload read as a return's operand */
struct OneCompound {
    Storage storage;
    StatementIndex compound;
    OneCompound()
    {
        auto record = zeroed<Storage::StatementRecord>();
        record.kind = StatementKind::Compound;
        record.payload.statements = {};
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
Analysed<uint32_t> refused()
{
    return Failed{Failure::Unsupported};
}

Analysed<uint64_t> passed_up()
{
    auto inner = refused();
    if (!inner)
        return inner.failure();
    return uint64_t{*inner};
}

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

int main()
{
    using namespace cplusplus::sema2;
    Nothing nothing;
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
    expect(fails(literal, literal_value_whole), false,
           "a literal's value, both halves");
    expect(fails(literal, literal_read_as_call), true,
           "a literal's payload read as a call's");
    expect(fails(compound, compound_read_as_return), true,
           "a compound statement's payload read as an operand");
    expect(fails(nothing, failure_kept_through_types), false,
           "a refusal passed up stays a refusal");
    expect(fails(nothing, failure_of_a_value), true, "the failure of a value");
    restored_in_order();
    OneClass x;
    OneClass y;
    class_identity(x, y);
    printf("sema2-model-test: %d failures\n", failures);
    return failures != 0;
}
