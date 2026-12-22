/*
 * invariants.cpp: what the model's handles and storage's indexes guarantee,
 * checked when sema2 compiles (doc/PLAN-sema2.md, "How the code reads").
 * Each concept asks whether an operation compiles where a rule would write
 * it; the static_asserts say which must and which must not.
 */
#include <stdint.h>
#include <concepts>
#include <type_traits>

#include "../model/class.h"
#include "../model/expression.h"
#include "../model/function.h"
#include "../model/lookup.h"
#include "../model/statement.h"
#include "storage.h"

namespace cplusplus::sema2
{

namespace
{

template <typename T>
constexpr bool plain =
    std::is_trivially_copyable_v<T> && std::is_trivially_destructible_v<T>;

template <typename A, typename B>
concept Comparable = requires(A a, B b) { a == b; };
template <typename I>
concept Ordered = requires(I a, I b) { a < b; };
template <typename I>
concept MadeFromPosition = requires(uint32_t p) { I::at(p); };
template <typename I>
concept ReadsPosition = requires(I i) { i.position(); };
template <typename I>
concept Advances = requires(I i) { i.after(1U); };

/* a range of the model: a range-for walks it, and what it has stored is
   asked without a walk */
template <typename R>
concept SizedRange = requires(const R r) {
    r.begin() != r.end();
    *r.begin();
    { r.size() } -> std::same_as<uint32_t>;
    { r.empty() } -> std::same_as<bool>;
};
static_assert(SizedRange<ParameterList> && SizedRange<Expression::Arguments> &&
              SizedRange<Statement::Statements> &&
              SizedRange<Statement::Variables>);
/* a scope's members are a list: no size without a walk */
static_assert(!SizedRange<Scope>);

/* handles go by value, records move with realloc */
static_assert(plain<Declaration> && plain<Function> && plain<Variable> &&
              plain<Class> && plain<DataMember> && plain<Namespace> &&
              plain<Template> && plain<Scope> && plain<Expression> &&
              plain<Statement> && plain<Type> && plain<Name> &&
              plain<Location>);
static_assert(plain<Storage::ExpressionRecord> &&
              plain<Storage::StatementRecord> &&
              plain<Storage::DeclarationRecord> &&
              plain<Storage::ScopeRecord> && plain<Storage::FunctionRecord> &&
              plain<Storage::VariableRecord> && plain<StoredType> &&
              plain<ParameterRecord>);
/* a kind's payload in a union: trivially copyable, so records still move
   with realloc, and 4-aligned (a literal's value in two halves) */
static_assert(plain<Storage::ExpressionRecord::Payload> &&
              plain<Storage::StatementRecord::Payload> &&
              alignof(Storage::ExpressionRecord) == 4 &&
              alignof(Storage::StatementRecord) == 4);
/* (a sizeof's payload is no larger than an assignment's) */
static_assert(sizeof(Storage::ExpressionRecord::Measured) <=
              sizeof(Storage::ExpressionRecord::Assigning));
/* a record holds no storage pointer for its type: a type is its form,
   its fundamental kind, and a class's declaration index or a compound
   type's record index in one union */
/* every expression, statement, template and class of a translation unit
   has a record: a kind that needs more keeps it in a table of its own */
static_assert(sizeof(Storage::ExpressionRecord) <= 36);
static_assert(sizeof(Storage::StatementRecord) <= 24);
static_assert(sizeof(Storage::TemplateRecord) <= 76);
static_assert(sizeof(Storage::ClassRecord) <= 152);
static_assert(sizeof(StoredType) == 8 && alignof(StoredType) == 4);
/* a compound type is its kind and the stored type it is made from, and
   trivially copyable, so the interner's table moves with realloc and
   compares records as values */
static_assert(plain<CompoundTypeRecord> && sizeof(CompoundTypeRecord) == 16);

/* a declaration's kind comes with its record: no detail is made from a
   kind or a record alone, or without either */
static_assert(
    !std::is_default_constructible_v<DeclarationDetail> &&
    !std::is_constructible_v<DeclarationDetail, FunctionRecordIndex> &&
    !std::is_constructible_v<DeclarationDetail, VariableRecordIndex> &&
    !std::is_constructible_v<DeclarationDetail, DeclarationKind> &&
    !std::is_constructible_v<DeclarationDetail, TemplateParameterKind> &&
    !std::is_constructible_v<DeclarationDetail, DeclarationKind, uint32_t>);

/* an index or none in four bytes: none is the number 0 */
static_assert(sizeof(DeclarationIndex) == 4 &&
              sizeof(Optional<DeclarationIndex>) == 4 &&
              sizeof(Optional<ExpressionIndex>) == 4 &&
              sizeof(Optional<StatementIndex>) == 4 &&
              sizeof(Optional<ScopeIndex>) == 4 &&
              sizeof(Optional<ListIndex<ExpressionIndex>>) == 4);

/* only a table makes an index from a position, and only storage reads one */
static_assert(!MadeFromPosition<DeclarationIndex> &&
              !MadeFromPosition<ParameterIndex>);
static_assert(!ReadsPosition<DeclarationIndex> &&
              !ReadsPosition<ListIndex<StatementIndex>>);
static_assert(!std::is_constructible_v<DeclarationIndex, uint32_t> &&
              !std::is_convertible_v<DeclarationIndex, uint32_t>);

/* arithmetic only within a run of records made together */
static_assert(Advances<ParameterIndex> && Advances<TemplateParameterIndex> &&
              Advances<ListIndex<ExpressionIndex>>);
static_assert(!Advances<DeclarationIndex> && !Advances<ExpressionIndex> &&
              !Advances<ScopeIndex>);
/* no order between records: the model says what came first */
static_assert(!Ordered<DeclarationIndex> && !Ordered<ExpressionIndex>);

/* an index compares with its own table's alone */
static_assert(Comparable<DeclarationIndex, DeclarationIndex> &&
              !Comparable<DeclarationIndex, ScopeIndex> &&
              !Comparable<DeclarationIndex, uint32_t> &&
              !Comparable<FunctionRecordIndex, VariableRecordIndex>);

/* handles: within the declaration hierarchy, never across families */
static_assert(Comparable<Declaration, Function> &&
              Comparable<Function, Declaration> &&
              Comparable<Declaration, Class>);
static_assert(!Comparable<Expression, Statement> &&
              !Comparable<Declaration, Scope> &&
              !Comparable<Expression, Declaration> &&
              !Comparable<Statement, Scope>);
/* nor a handle with an index */
static_assert(!Comparable<Declaration, DeclarationIndex> &&
              !Comparable<Expression, ExpressionIndex>);

} // namespace

} // namespace cplusplus::sema2
