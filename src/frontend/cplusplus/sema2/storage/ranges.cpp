/*
 * ranges.cpp: the model's ranges are standard ranges (iterator.h), so that
 * std::views take them; reverse needs the bidirectional ones.  (Here, not in
 * model/: some of their accessors are in line in model-inline.h.)
 */
#include "storage.h"
#include "../model/expression.h"
#include "../model/lookup.h"
#include "../model/statement.h"
#include "../model/type.h"
#include <ranges>

namespace cplusplus::sema2
{

static_assert(std::ranges::bidirectional_range<BaseList>);
static_assert(std::ranges::bidirectional_range<ParameterList>);
static_assert(std::ranges::bidirectional_range<Statement::Variables>);
static_assert(std::ranges::bidirectional_range<Statement::Statements>);
static_assert(std::ranges::bidirectional_range<Expression::Arguments>);
static_assert(std::ranges::bidirectional_range<Expression::TraitArguments>);
static_assert(std::ranges::bidirectional_range<Template::Parameters>);
static_assert(std::ranges::forward_range<Enumeration::Enumerators>);
static_assert(std::ranges::forward_range<FunctionType::ParameterTypes>);
static_assert(std::ranges::forward_range<LookupResult>);
static_assert(std::ranges::bidirectional_range<ScratchFrame<Type>>);
static_assert(std::ranges::forward_range<Scope>);
static_assert(std::ranges::forward_range<Scope::MembersAfter>);

} // namespace cplusplus::sema2
