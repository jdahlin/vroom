/*
 * context.cpp: sema2's context: the model's records, and where analysis
 * is.
 */
#include "context.h"

#include <algorithm>

namespace cplusplus::sema2
{

Expression Context::prvalue_literal(Location at, Type type, uint64_t value,
                                    LiteralCategory category)
{
    return Expression(
        storage,
        storage.expressions.append(
            {.type = type.stored(),
             .category = ValueCategory::Prvalue,
             .kind = ExpressionKind::Literal,
             .where = at,
             .payload = {.literal = {.low = static_cast<uint32_t>(value),
                                     .high = static_cast<uint32_t>(value >> 32),
                                     .category = category}}}));
}

void Context::mark_lowering_nonconstant(Expression e)
{
    storage.expressions[e.index()].lowering_nonconstant = true;
}

void Context::parenthesized(Expression e)
{
    uint8_t &count = storage.expressions[e.index()].parentheses;
    if (count < UINT8_MAX)
        count++;
}

Expression Context::type_trait(Location at, Type type, uint32_t value,
                               TypeTraitKind trait,
                               CheckedSpan<const Type> arguments)
{
    Storage::TypeTraitRecord record{
        .trait = trait, .arity = static_cast<uint8_t>(arguments.size())};
    for (size_t i = 0; i < arguments.size(); i++)
        record.arguments[i] = arguments[i].stored();
    TypeTraitIndex index = storage.type_traits.append(record);
    return Expression(
        storage,
        storage.expressions.append(
            {.type = type.stored(),
             .category = ValueCategory::Prvalue,
             .kind = ExpressionKind::TypeTrait,
             .where = at,
             .payload = {.type_trait = {.value = value, .record = index}}}));
}

Expression Context::noexcept_result(Location at, Type type, Expression operand,
                                    bool value)
{
    return Expression(storage,
                      storage.expressions.append(
                          {.type = type.stored(),
                           .category = ValueCategory::Prvalue,
                           .kind = ExpressionKind::Noexcept,
                           .where = at,
                           .payload = {.noexcept_ = {.operand = operand.index(),
                                                     .value = value}}}));
}

Expression Context::size_of(Location at, Type type, uint32_t value,
                            bool alignof_, Optional<Expression> operand,
                            Type measured)
{
    Storage::ExpressionRecord::Measured payload{
        .value = value,
        .of = {.type = measured.stored()},
        .alignof_ = alignof_,
        .of_expression = static_cast<bool>(operand)};
    if (operand)
        payload.of.operand = operand->index();
    return Expression(storage, storage.expressions.append(
                                   {.type = type.stored(),
                                    .category = ValueCategory::Prvalue,
                                    .kind = ExpressionKind::SizeOf,
                                    .where = at,
                                    .payload = {.measured = payload}}));
}

Expression Context::member_access(Location at, Expression object,
                                  DataMember member, Type type,
                                  ValueCategory category, bool arrow)
{
    return Expression(storage,
                      storage.expressions.append(
                          {.type = type.stored(),
                           .category = category,
                           .kind = ExpressionKind::Member,
                           .where = at,
                           .payload = {.member = {.object = object.index(),
                                                  .member = member.index(),
                                                  .arrow = arrow}}}));
}

/* [expr.type]/1: an expression's type, a reference's adjusted to T */
static Type referred_type(Type type)
{
    if (auto reference = type.as_reference())
        return reference->referred();
    return type;
}

Expression Context::enumerator_expression(Location at, Enumerator enumerator)
{
    return Expression(
        storage,
        storage.expressions.append(
            {.type = enumerator.type().stored(),
             .category = ValueCategory::Prvalue,
             .kind = ExpressionKind::Enumerator,
             .where = at,
             .payload = {.name = {.declaration = enumerator.index()}}}));
}

Expression Context::name_expression(Location at, Variable variable)
{
    return Expression(
        storage, storage.expressions.append(
                     /* [expr.type]/1: "If an expression initially has the
                        type 'reference to T', the type is adjusted to T
                        prior to any further analysis"; a reference
                        names its object, an lvalue ([expr.prim.id.unqual]/2) */
                     {.type = referred_type(variable.type()).stored(),
                      .category = ValueCategory::Lvalue,
                      .kind = ExpressionKind::Name,
                      .where = at,
                      .payload = {.name = {.declaration = variable.index()}}}));
}

Expression Context::lvalue_to_rvalue(Expression glvalue)
{
    /* [expr.ass]/5: "A simple assignment whose left operand is of a
       volatile-qualified type is deprecated ([depr.volatile.type]) unless
       the (possibly parenthesized) assignment is a discarded-value
       expression or an unevaluated operand" (clang warns of its value
       read, at the assignment) */
    if (glvalue.kind() == ExpressionKind::Assignment &&
        !glvalue.compound_operator() && glvalue.type().is_volatile())
        warning(glvalue.assigned_object().where(), "deprecated-volatile",
                "use of result of assignment to object of volatile-qualified "
                "type '{}' is deprecated",
                glvalue.type());
    return Expression(
        storage,
        storage.expressions.append(
            /* [conv.lval]/1: "If T is a non-class type, the type of the
               prvalue is the cv-unqualified version of T" (a class type's
               copy is refused before) */
            {.type = glvalue.type().unqualified().stored(),
             .category = ValueCategory::Prvalue,
             .kind = ExpressionKind::LvalueToRvalue,
             .where = glvalue.where(),
             .payload = {.lvalue_to_rvalue = {.glvalue = glvalue.index()}}}));
}

Expression Context::convert(Expression prvalue, Type to,
                            ConversionKind conversion, WrittenCast written)
{
    return Expression(
        storage, storage.expressions.append(
                     {.type = to.stored(),
                      .category = ValueCategory::Prvalue,
                      .kind = ExpressionKind::Conversion,
                      .where = prvalue.where(),
                      .payload = {.conversion = {.prvalue = prvalue.index(),
                                                 .conversion = conversion,
                                                 .written = written}}}));
}

Expression Context::cast(Location at, Expression prvalue, Type to,
                         ConversionKind conversion, WrittenCast written)
{
    Expression made = convert(prvalue, to, conversion, written);
    if (written == WrittenCast::Reinterpret)
        storage.expressions[made.index()].where = at;
    return made;
}

Type Context::type_of(Function function)
{
    ScratchFrame<Type> types(scratch);
    ParameterList parameters = function.parameters();
    for (Parameter parameter : parameters)
        types.append(parameter.type.unqualified());
    return Type::function_of(storage, function.return_type(), types.span(),
                             parameters.variadic(), parameters.non_throwing());
}

Expression Context::function_name(Location at, Function function)
{
    return Expression(
        storage, storage.expressions.append(
                     {.type = type_of(function).stored(),
                      .category = ValueCategory::Lvalue,
                      .kind = ExpressionKind::Name,
                      .where = at,
                      .payload = {.name = {.declaration = function.index()}}}));
}

Expression Context::address_of(Location at, Expression operand, Type pointer)
{
    return Expression(
        storage, storage.expressions.append(
                     {.type = pointer.stored(),
                      .category = ValueCategory::Prvalue,
                      .kind = ExpressionKind::AddressOf,
                      .where = at,
                      .payload = {.unary = {.glvalue = operand.index()}}}));
}

Expression Context::assignment(Location at, Expression object,
                               Expression operand, Expression value,
                               Optional<BinaryOperator> compound)
{
    binaries++;
    BinaryOperator op = BinaryOperator::Add;
    if (compound)
        op = *compound;
    return Expression(
        storage, storage.expressions.append(
                     {.type = object.type().stored(),
                      .category = ValueCategory::Lvalue,
                      .kind = ExpressionKind::Assignment,
                      .where = at,
                      .payload = {.assignment = {.object = object.index(),
                                                 .value = value.index(),
                                                 .operand = operand.index(),
                                                 .op = op,
                                                 .compound = static_cast<bool>(
                                                     compound)}}}));
}

Expression Context::assigned(Location at, Type type)
{
    return Expression(
        storage, storage.expressions.append({.type = type.stored(),
                                             .category = ValueCategory::Prvalue,
                                             .kind = ExpressionKind::Assigned,
                                             .where = at,
                                             .payload = {}}));
}

Expression Context::unary(Location at, UnaryOperator op, Expression operand,
                          Type type)
{
    binaries++;
    return Expression(
        storage, storage.expressions.append(
                     {.type = type.stored(),
                      .category = ValueCategory::Prvalue,
                      .kind = ExpressionKind::Unary,
                      .where = at,
                      .payload = {.unary_operation = {
                                      .operand = operand.index(), .op = op}}}));
}

Expression Context::binary(Location at, BinaryOperator op, Expression left,
                           Expression right, Type type)
{
    binaries++;
    return Expression(storage,
                      storage.expressions.append(
                          {.type = type.stored(),
                           .category = ValueCategory::Prvalue,
                           .kind = ExpressionKind::Binary,
                           .where = at,
                           .payload = {.binary = {.left = left.index(),
                                                  .right = right.index(),
                                                  .op = op}}}));
}

Expression Context::materialize(Expression prvalue)
{
    return Expression(
        storage, storage.expressions.append(
                     {.type = prvalue.type().stored(),
                      .category = ValueCategory::Xvalue,
                      .kind = ExpressionKind::Materialize,
                      .where = prvalue.where(),
                      .payload = {.unary = {.glvalue = prvalue.index()}}}));
}

Expression Context::indirection(Location at, Expression operand, Type object)
{
    return Expression(
        storage, storage.expressions.append(
                     {.type = object.stored(),
                      .category = ValueCategory::Lvalue,
                      .kind = ExpressionKind::Indirection,
                      .where = at,
                      .payload = {.unary = {.glvalue = operand.index()}}}));
}

/* a run of a list: the elements' indexes, appended together */
template <typename Element, typename H>
static Run<Element> list(List<Element> &elements, CheckedSpan<const H> handles)
{
    Run<Element> run{.first = elements.next(), .count = handles.size()};
    for (H handle : handles)
        elements.append(handle.index());
    return run;
}
template <typename Element, typename H>
static Run<Element> list(List<Element> &elements,
                         const ScratchFrame<H> &handles)
{
    return list(elements, handles.span());
}

Expression Context::call(Location at, Function function,
                         const ScratchFrame<Expression> &arguments)
{
    /* [expr.call]/14: "A function call is an lvalue if the result type is
       an lvalue reference type or an rvalue reference to function type,
       an xvalue if the result type is an rvalue reference to object type,
       and a prvalue otherwise" (no function type is referred to yet),
       the type adjusted to T ([expr.type]/1); [expr.type]/2:
       "If a prvalue initially has the type cv T, where T is a
       cv-unqualified non-class, non-array type, the type of the
       expression is adjusted to T" (a class's cv stays) */
    Run<ExpressionIndex> run = list(storage.expression_lists, arguments.span());
    Storage::ExpressionRecord record =
        call_result(function.return_type(), ExpressionKind::Call, at);
    record.payload = {.call = {.function = function.index(), .arguments = run}};
    return {storage, storage.expressions.append(record)};
}

Expression Context::member_call(Location at, Function function,
                                Expression object_pointer,
                                const ScratchFrame<Expression> &arguments)
{
    /* (the object's pointer first, then the arguments: one run) */
    ScratchFrame<Expression> all(scratch);
    all.append(object_pointer);
    for (Expression argument : arguments)
        all.append(argument);
    Run<ExpressionIndex> run = list(storage.expression_lists, all.span());
    Storage::ExpressionRecord record =
        call_result(function.return_type(), ExpressionKind::MemberCall, at);
    record.payload = {.call = {.function = function.index(), .arguments = run}};
    return {storage, storage.expressions.append(record)};
}

Expression Context::this_pointer(Location at, Type pointer)
{
    return Expression(
        storage, storage.expressions.append({.type = pointer.stored(),
                                             .category = ValueCategory::Prvalue,
                                             .kind = ExpressionKind::This,
                                             .where = at}));
}

Storage::ExpressionRecord Context::call_result(Type result, ExpressionKind kind,
                                               Location at)
{
    ValueCategory category = ValueCategory::Prvalue;
    if (auto reference = result.as_reference()) {
        category = ValueCategory::Xvalue;
        if (reference->is_lvalue())
            category = ValueCategory::Lvalue;
        result = reference->referred();
    } else if (!result.as_class()) {
        result = result.unqualified();
    }
    return {.type = result.stored(),
            .category = category,
            .kind = kind,
            .where = at};
}

/* [expr.call]/14, as of a call of a named function: of the function type
   `callee` points to */
Expression Context::call_through(Location at, Expression callee,
                                 const ScratchFrame<Expression> &arguments)
{
    Run<ExpressionIndex> run = list(storage.expression_lists, arguments.span());
    FunctionType function =
        *callee.type().as_pointer()->pointee().as_function_type();
    Storage::ExpressionRecord record =
        call_result(function.return_type(), ExpressionKind::IndirectCall, at);
    record.payload = {
        .call_through = {.callee = callee.index(), .arguments = run}};
    return {storage, storage.expressions.append(record)};
}

/* an operand's index, or none */
static Optional<ExpressionIndex> index_of(Optional<Expression> e)
{
    if (!e)
        return none_value;
    return e->index();
}

Statement Context::expression_statement(Location at,
                                        Optional<Expression> operand)
{
    return Statement(storage, storage.statements.append(
                                  {.kind = StatementKind::Expression,
                                   .where = at,
                                   .payload = {.operand = index_of(operand)}}));
}

void Context::initialize_variable(Variable variable, Expression initializer)
{
    Storage::DeclarationRecord &d = storage.declarations[variable.index()];
    storage.variables[d.detail.variable_record()].initializer =
        initializer.index();
}

Statement Context::return_statement(Location at, Optional<Expression> operand)
{
    return Statement(storage, storage.statements.append(
                                  {.kind = StatementKind::Return,
                                   .where = at,
                                   .payload = {.operand = index_of(operand)}}));
}

Statement Context::compound_statement(Location at,
                                      const ScratchFrame<Statement> &statements)
{
    Run<StatementIndex> run = list(storage.statement_lists, statements);
    return Statement(
        storage, storage.statements.append({.kind = StatementKind::Compound,
                                            .where = at,
                                            .payload = {.statements = run}}));
}

Statement Context::declaration_statement(Location at,
                                         const ScratchFrame<Variable> &declared)
{
    Run<DeclarationIndex> run = list(storage.variable_lists, declared);
    return Statement(
        storage, storage.statements.append({.kind = StatementKind::Declaration,
                                            .where = at,
                                            .payload = {.variables = run}}));
}

void Context::enter_function(Type returns, ParameterList parameters)
{
    return_type = returns;
    current = Scope(storage, region(none_value, ScopeKind::FunctionParameters));
    /* [basic.scope.param]/1: each named parameter is a variable of the
       function parameter scope */
    for (Parameter parameter : parameters)
        if (parameter.name)
            declare_variable(parameter.where, *parameter.name, parameter.type,
                             {.duration = StorageDuration::Automatic,
                              .constexpr_ = false,
                              .internal = false,
                              .defined = true});
}

DeclarationIndex Context::next_declaration() const
{
    return storage.declarations.next();
}

void Context::enter_block()
{
    current = Scope(storage, region(none_value, ScopeKind::Block));
}

Context::Context(TokenStream &tokens, int errfd)
    : Diagnostics(tokens, errfd),
      current(storage, region(none_value, ScopeKind::Namespace)),
      global(current)
{
}

ScopeIndex Context::region(Optional<DeclarationIndex> owner, ScopeKind kind)
{
    /* (the first region is the global namespace's, in none) */
    Optional<ScopeIndex> enclosing;
    if (storage.scopes.size())
        enclosing = current.index();
    return storage.scopes.append({.owner = owner,
                                  .enclosing = enclosing,
                                  .kind = kind,
                                  .first = none_value,
                                  .last = none_value});
}

DeclarationIndex Context::declare(Name name, Location at, Declared declared)
{
    /* [dcl.link]/5: "A C language linkage is ignored in determining the
       language linkage of the names of class members", and a local name
       has none */
    bool namespace_member = current.kind() == ScopeKind::Namespace;
    DeclarationIndex made = storage.declarations.append(
        {.name = name,
         .where = at,
         .defined = declared.defined,
         .internal = declared.internal,
         .c_language = c_language && namespace_member,
         .detail = declared.detail,
         .scope = current.index(),
         .next = none_value,
         .same_name = none_value});
    chain_name(name, made);
    Storage::ScopeRecord &here = storage.scopes[current.index()];
    if (here.last)
        storage.declarations[*here.last].next = made;
    else
        here.first = made;
    here.last = made;
    return made;
}

/* its name's chain in the current scope: an overload set, or a
   declaration a later one hides */
void Context::chain_name(Name name, DeclarationIndex made)
{
    if (auto same = storage.names.first(current.index(), name)) {
        DeclarationIndex tail = *same;
        while (auto after = storage.declarations[tail].same_name)
            tail = *after;
        storage.declarations[tail].same_name = made;
    } else
        storage.names.add(current.index(), name, made);
}

Declaration Context::declare_using(Location at, Declaration target)
{
    Name name = target.name();
    DeclarationIndex made = storage.declarations.append(
        {.name = name,
         .where = at,
         .defined = true,
         .internal = false,
         .c_language = false,
         .detail = DeclarationDetail::using_target(target.index()),
         .scope = current.index(),
         .next = none_value,
         .same_name = none_value});
    chain_name(name, made);
    return {storage, made};
}

FunctionParameters Context::parameters_start() const
{
    return {.first = storage.parameters.next(), .count = 0, .variadic = false};
}

void Context::add_parameter(FunctionParameters &list, Parameter parameter)
{
    storage.parameters.append({.type = parameter.type.stored(),
                               .where = parameter.where,
                               .name = parameter.name});
    list.count++;
}

void Context::drop_parameters(FunctionParameters list)
{
    if (list.first.after(list.count) == storage.parameters.next())
        storage.parameters.truncate(list.first);
}

Function Context::declare_function(Location at, Name name, Type returns,
                                   FunctionParameters parameters, bool main,
                                   ConstexprKind constexpr_kind, bool internal)
{
    FunctionRecordIndex record =
        storage.functions.append({.return_type = returns.stored(),
                                  .parameters = parameters,
                                  .definition_parameters = parameters,
                                  .parameter_scope = none_value,
                                  .constexpr_kind = constexpr_kind,
                                  .body = none_value,
                                  .main = main});
    return Function(storage,
                    declare(name, at,
                            {.detail = DeclarationDetail::function(record),
                             .defined = false,
                             .internal = internal}));
}

void Context::define_function(Function function, Statement body,
                              FunctionParameters parameters,
                              Scope parameter_scope)
{
    Storage::DeclarationRecord &d = storage.declarations[function.index()];
    d.defined = true;
    Storage::FunctionRecord &f = storage.functions[d.detail.function_record()];
    f.body = body.index();
    f.definition_parameters = parameters;
    f.parameter_scope = parameter_scope.index();
}

Variable Context::declare_variable(Location at, Name name, Type type,
                                   VariableSpecifics specifics)
{
    VariableRecordIndex record =
        storage.variables.append({.type = type.stored(),
                                  .initializer = none_value,
                                  .constexpr_ = specifics.constexpr_,
                                  .duration = specifics.duration});
    return Variable(storage,
                    declare(name, at,
                            {.detail = DeclarationDetail::variable(record),
                             .defined = specifics.defined,
                             .internal = specifics.internal}));
}

Type Context::function_type(Type returns, FunctionParameters list)
{
    ScratchFrame<Type> types(scratch);
    for (Parameter parameter : parameter_list(list))
        types.append(parameter.type.unqualified());
    return Type::function_of(storage, returns, types.span(), list.variadic,
                             list.non_throwing);
}

Type Context::pointer_to_throwing(FunctionType function)
{
    return pointer_to(function.without_noexcept(storage));
}

FunctionParameters Context::parameters_of(FunctionType type, Location at)
{
    FunctionParameters list = parameters_start();
    list.variadic = type.is_variadic();
    list.non_throwing = type.is_noexcept();
    for (Type parameter : type.parameter_types())
        add_parameter(list,
                      {.type = parameter, .where = at, .name = none_value});
    return list;
}

void Context::remember_constant(Variable variable, Optional<uint64_t> value)
{
    Storage::VariableRecord &record =
        storage.variables[storage.declarations[variable.index()]
                              .detail.variable_record()];
    record.constant = ConstantState::NotConstant;
    if (value) {
        record.constant = ConstantState::Constant;
        record.value = *value;
    }
}

bool Context::begin_constant(Variable variable)
{
    Storage::VariableRecord &record =
        storage.variables[storage.declarations[variable.index()]
                              .detail.variable_record()];
    if (record.constant == ConstantState::Evaluating)
        return false;
    record.constant = ConstantState::Evaluating;
    return true;
}

void Context::end_constant(Variable variable,
                           Optional<Optional<uint64_t>> found)
{
    if (found) {
        remember_constant(variable, *found);
        return;
    }
    storage
        .variables[storage.declarations[variable.index()]
                       .detail.variable_record()]
        .constant = ConstantState::Unknown;
}

void Context::define_variable(Variable variable)
{
    storage.declarations[variable.index()].defined = true;
}

void Context::complete_variable_type(Variable variable, Type completed)
{
    storage
        .variables[storage.declarations[variable.index()]
                       .detail.variable_record()]
        .type = completed.stored();
}

Template
Context::declare_template(Location at, Name name, DeclarationKind templated,
                          const ScratchFrame<TemplateParameter> &parameters)
{
    TemplateParameterIndex first = storage.template_parameters.next();
    for (TemplateParameter parameter : parameters)
        storage.template_parameters.append(parameter);
    TemplateRecordIndex record = storage.templates.append(
        {.templated = templated, .first = first, .count = parameters.size()});
    Scope parameters_region = current;
    current = *current.enclosing();
    DeclarationIndex declared =
        declare(name, at,
                {.detail = DeclarationDetail::template_(record),
                 .defined = false,
                 .internal = false});
    current = parameters_region;
    return {storage, declared};
}

Scope Context::template_parameter_scope(
    const ScratchFrame<TemplateParameter> &parameters)
{
    Scope region(storage,
                 this->region(none_value, ScopeKind::TemplateParameters));
    Restore<Scope> entered(current, region);
    for (TemplateParameter parameter : parameters)
        if (parameter.name)
            declare(*parameter.name, parameter.where,
                    {.detail =
                         DeclarationDetail::template_parameter(parameter.kind),
                     .defined = true,
                     .internal = false});
    return region;
}

void Context::redeclare_template(
    Template declared, const ScratchFrame<TemplateParameter> &parameters,
    bool definition)
{
    Storage::DeclarationRecord &d = storage.declarations[declared.index()];
    const Storage::TemplateRecord &t =
        storage.templates[d.detail.template_record()];
    check_element(parameters.size() == t.count);
    /* (the two lists in step) */
    for (uint32_t i = 0; i < t.count; i++)
        if (parameters[i].default_argument)
            storage.template_parameters[t.first.after(i)].default_argument =
                parameters[i].default_argument;
    if (definition)
        d.defined = true;
}

Class Context::declare_class(Location at, Name name, ClassKey key)
{
    /* (its region's owner is the class: the record follows) */
    DeclarationIndex declared = declare(
        name, at,
        {.detail = DeclarationDetail::class_type(storage.classes.next()),
         .defined = false,
         .internal = false});
    storage.classes.append(
        {.members = region(declared, ScopeKind::Class), .key = key});
    return {storage, declared};
}

Enumeration Context::declare_enumeration(Location at, Name name, bool scoped,
                                         FundamentalType fixed,
                                         FundamentalType promotion)
{
    DeclarationIndex declared = declare(
        name, at,
        {.detail = DeclarationDetail::enumeration(storage.enumerations.next()),
         .defined = false,
         .internal = false});
    storage.enumerations.append(
        {.members = region(declared, ScopeKind::Enumeration),
         .first = none_value,
         .underlying = fixed,
         .promotion = promotion,
         .scoped = scoped,
         .fixed = fixed != FundamentalType::None});
    return {storage, declared};
}

Enumerator Context::declare_enumerator(Location at, Name name, Enumeration of,
                                       FundamentalType initial, uint64_t value)
{
    EnumeratorRecordIndex record = storage.enumerators.append(
        {.enumeration = of.index(), .initial = initial, .value = value});
    DeclarationIndex made =
        declare(name, at,
                {.detail = DeclarationDetail::enumerator(record),
                 .defined = true,
                 .internal = false});
    Storage::EnumerationRecord &e =
        storage.enumerations[storage.declarations[of.index()]
                                 .detail.enumeration_record()];
    if (!e.first)
        e.first = made;
    e.count++;
    return {storage, made};
}

void Context::define_enumeration(Enumeration defined,
                                 const EnumerationCompletion &completed)
{
    storage.declarations[defined.index()].defined = true;
    Storage::EnumerationRecord &e =
        storage.enumerations[storage.declarations[defined.index()]
                                 .detail.enumeration_record()];
    e.underlying = completed.underlying;
    e.promotion = completed.promotion;
    e.value_bits = static_cast<uint8_t>(completed.value_bits);
    e.signed_values = completed.signed_values;
}

DataMember Context::declare_data_member(Location at, Name name, Type type,
                                        bool mutable_)
{
    VariableRecordIndex record =
        storage.variables.append({.type = type.stored(),
                                  .initializer = none_value,
                                  .mutable_ = mutable_});
    return DataMember(storage,
                      declare(name, at,
                              {.detail = DeclarationDetail::data_member(record),
                               .defined = true,
                               .internal = false}));
}

void Context::name_for_linkage(Declaration unnamed, Name name)
{
    storage.declarations[unnamed.index()].name = name;
}

void Context::declare_type_alias(Location at, Name name, Type type)
{
    VariableRecordIndex record = storage.variables.append(
        {.type = type.stored(), .initializer = none_value});
    declare(name, at,
            {.detail = DeclarationDetail::type_alias(record),
             .defined = true,
             .internal = false});
}

/* [class.prop]/3: a standard-layout class "has the same access control
   ([class.access]) for all non-static data members" and members of
   standard-layout types (its other conditions: no virtual function or
   base class, which the model has not); each member's class is complete
   before it, so its answer is already known */
static bool standard_layout(Class c)
{
    uint8_t access = c.data_member_access();
    bool standard = (access & (access - 1)) == 0;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Type e = member->type();
        while (auto array = e.as_array())
            e = array->element();
        if (auto inner = e.unqualified().as_class())
            standard = standard && inner->is_standard_layout();
    }
    return standard;
}

void Context::define_class(Class defined)
{
    storage.declarations[defined.index()].defined = true;
    storage.classes[storage.declarations[defined.index()].detail.class_record()]
        .standard_layout = standard_layout(defined);
    lay_out(defined);
}

Optional<ObjectLayout> Context::layout(Type type) const
{
    if (type.as_pointer() || type.as_reference())
        return pointer_layout();
    if (auto array = type.as_array()) {
        if (!array->has_bound() || array->is_variable())
            return none_value;
        auto element = layout(array->element());
        if (!element)
            return none_value;
        return ObjectLayout{.size = element->size * array->bound(),
                            .alignment = element->alignment};
    }
    if (auto class_ = type.as_class()) {
        if (!class_->is_defined() || !class_->size())
            return none_value;
        return ObjectLayout{.size = class_->size(),
                            .alignment = class_->alignment()};
    }
    if (type.as_function_type())
        return none_value;
    return fundamental_layout(type.fundamental_type());
}

/*
 * [abi:class-types] II, IV for a class of no base class and no virtual
 * function (what the model has): each non-static data member in
 * declaration order at the next offset its alignment allows after the
 * ones before it (a union's all at 0), a reference as a pointer; the size
 * the end of the last, rounded up to the class's alignment, the largest
 * of its members'; a class of no data member takes one byte
 * ([intro.object]/8: a complete object has a nonzero size).  Ported from
 * abi/itanium/layout.cpp's data_member and finalization.
 */
void Context::lay_out(Class c)
{
    bool union_ = c.key() == ClassKey::Union;
    uint64_t data_size = 0;
    uint32_t alignment = 1;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        auto placed = layout(member->type());
        if (!placed)
            return;
        uint64_t offset = 0;
        if (!union_)
            offset = (data_size + placed->alignment - 1) / placed->alignment *
                     placed->alignment;
        storage
            .variables[storage.declarations[member->index()]
                           .detail.variable_record()]
            .value = offset;
        data_size = std::max(data_size, offset + placed->size);
        alignment = std::max(alignment, placed->alignment);
    }
    uint64_t size = (data_size + alignment - 1) / alignment * alignment;
    if (!size)
        size = alignment;
    Storage::ClassRecord &record =
        storage.classes[storage.declarations[c.index()].detail.class_record()];
    record.size = size;
    record.alignment = alignment;
}

void Context::member_accessed(Declaration member, MemberAccess access,
                              bool written)
{
    /* (8: written, the bit beside the access's) */
    auto bits = static_cast<uint8_t>(access);
    if (written)
        bits |= 8;
    storage.declarations[member.index()].access = bits;
}

void Context::data_member_accessed(Class c, MemberAccess access)
{
    storage.classes[storage.declarations[c.index()].detail.class_record()]
        .data_member_access |= static_cast<uint8_t>(access);
}

Namespace Context::declare_namespace(Location at, Name name, bool inline_)
{
    /* (its region's owner is the namespace: the record follows) */
    DeclarationIndex declared = declare(
        name, at,
        {.detail = DeclarationDetail::namespace_(storage.namespaces.next()),
         .defined = true,
         .internal = false});
    storage.namespaces.append(
        {.members = region(declared, ScopeKind::Namespace),
         .inline_ = inline_});
    if (inline_)
        storage.scopes[current.index()].inline_namespaces = true;
    return {storage, declared};
}

} // namespace cplusplus::sema2
