/*
 * context.cpp: sema2's context: the model's records, and where analysis
 * is.
 */
#include "context.h"
#include "expression-nodes.h"

#include <algorithm>
#include <ranges>

namespace cplusplus::sema2
{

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

Type Context::type_of(Function function)
{
    ScratchFrame<Type> types(scratch);
    ParameterList parameters = function.parameters();
    for (Parameter parameter : parameters)
        types.append(parameter.type.unqualified());
    return Type::function_of(storage, function.return_type(), types.span(),
                             parameters.variadic(), parameters.non_throwing());
}

void *Context::node_slot()
{
    void *slot = node_slots[next_node_slot].data();
    next_node_slot = (next_node_slot + 1) % node_slots.size();
    return slot;
}

Expression Context::append(const Storage::ExpressionRecord &record)
{
    /* how many operators were applied (binary_count) */
    if (record.kind == ExpressionKind::Binary ||
        record.kind == ExpressionKind::Unary ||
        record.kind == ExpressionKind::Assignment)
        binaries++;
    return {storage, storage.expressions.append(record)};
}

Run<ExpressionIndex> Context::listed(CheckedSpan<const Expression> expressions)
{
    Run<ExpressionIndex> run{.first = storage.expression_lists.next(),
                             .count = expressions.size()};
    for (Expression e : expressions)
        storage.expression_lists.append(e.index());
    return run;
}

void *ExpressionNode::operator new(size_t size, Context &context)
{
    static_assert(sizeof(ExpressionNode) <= 64);
    (void)size;
    /* a header of 16 bytes holds the context, the node follows it */
    auto *slot = static_cast<unsigned char *>(context.node_slot());
    Context *made = &context;
    memcpy(slot, &made, sizeof made);
    return slot + 16;
}

Context *ExpressionNode::header_context(const ExpressionNode *node)
{
    Context *made{};
    /* the node's storage is a slot after its header */
    memcpy(&made,
           static_cast<const unsigned char *>(static_cast<const void *>(node)) -
               16,
           sizeof made);
    return made;
}

Expression::Expression(const ExpressionNode *made)
    : Expression(made->context->append(made->record))
{
}

/* [expr.call]/14: "A function call is an lvalue if the result type is an
   lvalue reference type or an rvalue reference to function type, an
   xvalue if the result type is an rvalue reference to object type, and a
   prvalue otherwise" (no function type is referred to yet), the type
   adjusted to T ([expr.type]/1); [expr.type]/2: "If a prvalue initially
   has the type cv T, where T is a cv-unqualified non-class, non-array
   type, the type of the expression is adjusted to T" (a class's cv
   stays) */
void ExpressionNode::returns(Type result)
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
    record.type = result.stored();
    record.category = category;
}

LvalueToRvalue::LvalueToRvalue(Expression glvalue)
    : ExpressionNode(glvalue.where(), glvalue.type().unqualified(),
                     ValueCategory::Prvalue, ExpressionKind::LvalueToRvalue,
                     {.lvalue_to_rvalue = {.glvalue = glvalue.index()}})
{
    /* [expr.ass]/5: "A simple assignment whose left operand is of a
       volatile-qualified type is deprecated ([depr.volatile.type]) unless
       the (possibly parenthesized) assignment is a discarded-value
       expression or an unevaluated operand" (clang warns of its value
       read, at the assignment) */
    if (glvalue.kind() == ExpressionKind::Assignment &&
        !glvalue.compound_operator() && glvalue.type().is_volatile())
        made_in().warning(
            glvalue.assigned_object().where(), "deprecated-volatile",
            "use of result of assignment to object of volatile-qualified "
            "type '{}' is deprecated",
            glvalue.type());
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

void Context::make_constructor(Function function, Class of)
{
    storage
        .functions[storage.declarations[function.index()]
                       .detail.function_record()]
        .constructor = true;
    Storage::ClassRecord &record =
        storage.classes[storage.declarations[of.index()].detail.class_record()];
    record.constructors++;
    /* [class.default.ctor]/1: "If there is no user-declared constructor for
       class X, a non-explicit constructor having no parameters is
       implicitly declared as defaulted"; a declared one is not trivial
       (/3: "not user-provided"; make_defaulted's is) */
    ParameterList parameters = function.parameters();
    if (parameters.empty() && !parameters.variadic()) {
        record.default_constructor = function.index();
        record.nontrivial_default_constructor = true;
    }
    /* [class.copy.ctor]/1, /2: "A non-template constructor for class X is
       a copy constructor if its first parameter is of type X&, const X&,
       volatile X& or const volatile X&, and either there are no other
       parameters or else all other parameters have default arguments";
       /2, a move constructor's, is X&& (default arguments are not
       analysed yet: one parameter) */
    if (parameters.size() != 1 || parameters.variadic())
        return;
    auto reference = (*parameters.begin()).type.as_reference();
    /* (as_class first: an array's cv-unqualified type is another record,
       which unqualified() does not make) */
    Optional<Class> referred;
    if (reference)
        referred = reference->referred().as_class();
    if (referred && *referred == of) {
        record.copy_constructor_declared = true;
        record.nontrivial_copy = true;
        if (reference->is_lvalue())
            record.lvalue_copy_constructor = true;
        else
            record.move_constructor = function.index();
    }
}

void Context::make_destructor(Function function, Class of)
{
    Storage::ClassRecord &record =
        storage.classes[storage.declarations[of.index()].detail.class_record()];
    record.destructor = function.index();
    record.nontrivial_destructor = true;
}

void Context::make_defaulted(Function function, Class of)
{
    Storage::DeclarationRecord &d = storage.declarations[function.index()];
    d.defined = true;
    storage.functions[d.detail.function_record()].defaulted = true;
    Storage::ClassRecord &record =
        storage.classes[storage.declarations[of.index()].detail.class_record()];
    /* [class.dtor]/8: trivial "if it is not user-provided and if: the
       destructor is not virtual" and its subobjects' are */
    if (function.name().is_destructor()) {
        record.nontrivial_destructor = function.is_virtual();
        return;
    }
    if (!function.is_constructor())
        return;
    if (function.parameters().empty()) {
        record.nontrivial_default_constructor = false;
        return;
    }
    /* [class.copy.ctor]/11: a copy or move constructor is trivial "if it
       is not user-provided" (and its subobjects' are, decided at the
       class's closing brace): not trivial while another is user-provided */
    bool provided = false;
    for (Declaration member : of.members()) {
        auto other = member.as_function();
        if (!other || !other->is_constructor() || other->is_defaulted())
            continue;
        ParameterList parameters = other->parameters();
        if (parameters.size() != 1 || parameters.variadic())
            continue;
        auto reference = (*parameters.begin()).type.as_reference();
        provided = provided ||
                   (reference &&
                    reference->referred().unqualified() == Type::of_class(of));
    }
    record.nontrivial_copy = provided;
}

void Context::member_initializers(Function constructor,
                                  CheckedSpan<const Declaration> initialized,
                                  CheckedSpan<const Expression> initializers)
{
    Storage::FunctionRecord &record =
        storage.functions[storage.declarations[constructor.index()]
                              .detail.function_record()];
    /* (the two lists in step: Function::member_initializer) */
    check_element(initialized.size() == initializers.size());
    record.initialized = list(storage.variable_lists, initialized);
    record.initializers = list(storage.expression_lists, initializers);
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

void Context::default_member_initializer(DataMember member,
                                         Expression initializer)
{
    Storage::DeclarationRecord &d = storage.declarations[member.index()];
    storage.variables[d.detail.variable_record()].initializer =
        initializer.index();
    storage
        .classes[storage.declarations[member.scope().owner()->index()]
                     .detail.class_record()]
        .nontrivial_default_constructor = true;
}

Statement Context::return_statement(Location at, Optional<Expression> operand)
{
    return Statement(storage, storage.statements.append(
                                  {.kind = StatementKind::Return,
                                   .where = at,
                                   .payload = {.operand = index_of(operand)}}));
}

Statement Context::loop_statement(StatementKind kind, Location at,
                                  Optional<Statement> init,
                                  Optional<Expression> condition,
                                  Optional<Expression> increment,
                                  Statement body)
{
    Optional<StatementIndex> init_index;
    if (init)
        init_index = init->index();
    return Statement(storage,
                     storage.statements.append(
                         {.kind = kind,
                          .where = at,
                          .payload = {.loop = {.init = init_index,
                                               .condition = index_of(condition),
                                               .increment = index_of(increment),
                                               .body = body.index()}}}));
}

Statement Context::case_statement(Location at, Optional<uint64_t> value,
                                  Statement labeled)
{
    uint64_t bits = value.value_or(0);
    return Statement(
        storage,
        storage.statements.append(
            {.kind = StatementKind::Case,
             .where = at,
             .payload = {.labeled = {.low = static_cast<uint32_t>(bits),
                                     .high = static_cast<uint32_t>(bits >> 32),
                                     .is_default = !value,
                                     .statement = labeled.index()}}}));
}

Statement Context::jump(StatementKind kind, Location at)
{
    return Statement(
        storage,
        storage.statements.append(
            {.kind = kind, .where = at, .payload = {.operand = none_value}}));
}

Statement Context::if_statement(Location at, Optional<Statement> init,
                                Expression condition, Statement then,
                                Optional<Statement> otherwise)
{
    Optional<StatementIndex> init_index;
    if (init)
        init_index = init->index();
    Optional<StatementIndex> otherwise_index;
    if (otherwise)
        otherwise_index = otherwise->index();
    return Statement(
        storage,
        storage.statements.append(
            {.kind = StatementKind::If,
             .where = at,
             .payload = {.selection = {.init = init_index,
                                       .condition = condition.index(),
                                       .then = then.index(),
                                       .otherwise = otherwise_index}}}));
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

DeclarationIndex Context::create(Name name, Location at, Declared declared,
                                 Scope in)
{
    /* [dcl.link]/5: "A C language linkage is ignored in determining the
       language linkage of the names of class members", and a local name
       has none */
    bool namespace_member = in.kind() == ScopeKind::Namespace;
    return storage.declarations.append(
        {.name = name,
         .where = at,
         .defined = declared.defined,
         .internal = declared.internal,
         .c_language = c_language && namespace_member,
         .detail = declared.detail,
         .scope = in.index(),
         .next = none_value,
         .same_name = none_value});
}

void Context::publish(DeclarationIndex made)
{
    Storage::DeclarationRecord &record = storage.declarations[made];
    chain_name(record.scope, record.name, made);
    Storage::ScopeRecord &here = storage.scopes[record.scope];
    if (here.last)
        storage.declarations[*here.last].next = made;
    else
        here.first = made;
    here.last = made;
}

void Context::hide(DeclarationIndex made)
{
    Storage::DeclarationRecord &record = storage.declarations[made];
    Storage::ScopeRecord &here = storage.scopes[record.scope];
    record.hidden = true;
    record.next = here.hidden;
    here.hidden = made;
}

DeclarationIndex Context::declare(Name name, Location at, Declared declared)
{
    DeclarationIndex made = create(name, at, declared, current);
    publish(made);
    return made;
}

/* its name's chain in scope `in`: an overload set, or a declaration a
   later one hides */
void Context::chain_name(ScopeIndex in, Name name, DeclarationIndex made)
{
    if (auto same = storage.names.first(in, name)) {
        DeclarationIndex tail = *same;
        while (auto after = storage.declarations[tail].same_name)
            tail = *after;
        storage.declarations[tail].same_name = made;
    } else
        storage.names.add(in, name, made);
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
    chain_name(current.index(), name, made);
    return {storage, made};
}

FunctionParameters Context::parameters_start() const
{
    return {.first = storage.parameters.next(), .count = 0, .variadic = false};
}

void Context::add_parameter(FunctionParameters &list, Parameter parameter)
{
    /* (a list is one run: when another was made after its last parameter,
       an instantiation's while this one's declarator is read, its
       parameters so far are moved to the end) */
    if (!(list.first.after(list.count) == storage.parameters.next())) {
        ParameterIndex moved = storage.parameters.next();
        for (uint32_t i = 0; i < list.count; i++) {
            ParameterRecord copy = storage.parameters[list.first.after(i)];
            storage.parameters.append(copy);
        }
        list.first = moved;
    }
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

FunctionRecordIndex Context::function_record(Type returns,
                                             FunctionParameters parameters,
                                             bool main,
                                             ConstexprKind constexpr_kind)
{
    return storage.functions.append({.return_type = returns.stored(),
                                     .parameters = parameters,
                                     .definition_parameters = parameters,
                                     .parameter_scope = none_value,
                                     .constexpr_kind = constexpr_kind,
                                     .body = none_value,
                                     .main = main});
}

Function Context::declare_function(Location at, Name name, Type returns,
                                   FunctionParameters parameters, bool main,
                                   ConstexprKind constexpr_kind, bool internal)
{
    FunctionRecordIndex record =
        function_record(returns, parameters, main, constexpr_kind);
    return Function(storage,
                    declare(name, at,
                            {.detail = DeclarationDetail::function(record),
                             .defined = false,
                             .internal = internal}));
}

void Context::make_inline(Function function)
{
    storage
        .functions[storage.declarations[function.index()]
                       .detail.function_record()]
        .inline_ = true;
}

void Context::make_not_inline(Function function)
{
    storage
        .functions[storage.declarations[function.index()]
                       .detail.function_record()]
        .inline_ = false;
}

Function Context::declare_hidden_function(Scope target, Location at, Name name,
                                          Type returns,
                                          FunctionParameters parameters,
                                          ConstexprKind constexpr_kind)
{
    FunctionRecordIndex record =
        function_record(returns, parameters, false, constexpr_kind);
    DeclarationIndex made = create(
        name, at, {.detail = DeclarationDetail::function(record)}, target);
    hide(made);
    return {storage, made};
}

void Context::befriend(Class of, Declaration friend_)
{
    if (is_friend(of, friend_))
        return;
    Storage::ClassRecord &c =
        storage.classes[storage.declarations[of.index()].detail.class_record()];
    c.friends = storage.friends.append(
        {.of = of.index(), .friend_ = friend_.index(), .next = c.friends});
}

Optional<FriendIndex> Context::first_friend(Class of) const
{
    return storage
        .classes[storage.declarations[of.index()].detail.class_record()]
        .friends;
}

bool Context::is_friend(Class of, Declaration d) const
{
    for (Optional<FriendIndex> f = first_friend(of); f;
         f = storage.friends[*f].next)
        if (storage.friends[*f].friend_ == d.index())
            return true;
    return false;
}

Optional<Function> Context::hidden_friend(Scope target, Name name,
                                          ParameterList parameters) const
{
    for (Optional<DeclarationIndex> d = storage.scopes[target.index()].hidden;
         d; d = storage.declarations[*d].next) {
        auto function = Declaration(storage, *d).as_function();
        if (function && function->name() == name &&
            function->parameters() == parameters)
            return function;
    }
    return none_value;
}

Class Context::declare_hidden_class(Scope target, Location at, Name name,
                                    ClassKey key)
{
    DeclarationIndex declared = create(
        name, at,
        {.detail = DeclarationDetail::class_type(storage.classes.next())},
        target);
    /* (its region is enclosed by the namespace's) */
    Scope outer = current;
    current = target;
    storage.classes.append({.members = region(declared, ScopeKind::Class),
                            .key = key,
                            .first_base = storage.bases.next()});
    current = outer;
    hide(declared);
    return {storage, declared};
}

Optional<Class> Context::hidden_class(Scope target, Name name) const
{
    for (Optional<DeclarationIndex> d = storage.scopes[target.index()].hidden;
         d; d = storage.declarations[*d].next) {
        Declaration declared(storage, *d);
        if (declared.name() == name)
            if (auto c = declared.as_class())
                return c;
    }
    return none_value;
}

void Context::reveal(Declaration hidden)
{
    DeclarationIndex made = hidden.index();
    Storage::DeclarationRecord &record = storage.declarations[made];
    Storage::ScopeRecord &here = storage.scopes[record.scope];
    /* off the hidden list */
    if (here.hidden == made) {
        here.hidden = record.next;
    } else {
        DeclarationIndex before = *here.hidden;
        while (storage.declarations[before].next != made)
            before = *storage.declarations[before].next;
        storage.declarations[before].next = record.next;
    }
    record.hidden = false;
    record.next = none_value;
    publish(made);
}

Optional<Function>
Context::next_hidden_friend(Name name, Optional<FriendIndex> &cursor) const
{
    while (cursor) {
        const FriendRecord &f = storage.friends[*cursor];
        cursor = f.next;
        const Storage::DeclarationRecord &d = storage.declarations[f.friend_];
        if (d.hidden && d.name == name)
            if (auto function = Declaration(storage, f.friend_).as_function())
                return function;
    }
    return none_value;
}

void Context::make_final(Class c)
{
    storage.classes[storage.declarations[c.index()].detail.class_record()]
        .final_ = true;
}

void Context::make_virtual(Function function, Class of, Optional<uint32_t> slot,
                           bool final_)
{
    Storage::ClassRecord &record =
        storage.classes[storage.declarations[of.index()].detail.class_record()];
    Storage::FunctionRecord &f =
        storage.functions[storage.declarations[function.index()]
                              .detail.function_record()];
    record.polymorphic = true;
    if (auto primary = of.primary_base())
        record.vtable_functions =
            std::max(record.vtable_functions, primary->vtable_functions());
    f.virtual_ = true;
    f.final_ = final_;
    if (slot) {
        f.vtable_slot = *slot;
        return;
    }
    /* (a destructor's two: complete and deleting, [abi:vtable-components]) */
    f.vtable_slot = record.vtable_functions;
    record.vtable_functions++;
    if (function.name().is_destructor())
        record.vtable_functions++;
}

void Context::make_static_member(Function function)
{
    storage
        .functions[storage.declarations[function.index()]
                       .detail.function_record()]
        .static_member = true;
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

void Context::delete_function(Function function)
{
    Storage::DeclarationRecord &d = storage.declarations[function.index()];
    d.defined = true;
    storage.functions[d.detail.function_record()].deleted = true;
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
                    {.detail = DeclarationDetail::template_parameter(
                         storage.template_parameters.append(parameter)),
                     .defined = true,
                     .internal = false});
    return region;
}

void Context::set_pattern(Template declared, Declaration pattern)
{
    storage
        .templates[storage.declarations[declared.index()]
                       .detail.template_record()]
        .pattern = pattern.index();
}

Optional<SpecializationIndex> Context::find_specialization(
    Template of, CheckedSpan<const TemplateArgument> arguments) const
{
    const Storage::TemplateRecord &t =
        storage.templates[storage.declarations[of.index()]
                              .detail.template_record()];
    for (Optional<SpecializationIndex> s = t.specializations; s;
         s = storage.specializations[*s].next) {
        const Storage::SpecializationRecord &r = storage.specializations[*s];
        if (r.arguments.count != arguments.size())
            continue;
        bool same = true;
        for (uint32_t i = 0; i < arguments.size() && same; i++)
            same = storage.template_arguments[r.arguments.first.after(i)] ==
                   arguments[i];
        if (same)
            return *s;
    }
    return none_value;
}

SpecializationIndex
Context::add_specialization(Template of,
                            CheckedSpan<const TemplateArgument> arguments,
                            Declaration made)
{
    Run<TemplateArgument> run{.first = storage.template_arguments.next(),
                              .count = arguments.size()};
    for (const TemplateArgument &argument : arguments)
        storage.template_arguments.append(argument);
    Storage::TemplateRecord &t =
        storage.templates[storage.declarations[of.index()]
                              .detail.template_record()];
    SpecializationIndex s =
        storage.specializations.append({.of = of.index(),
                                        .arguments = run,
                                        .made = made.index(),
                                        .next = t.specializations});
    t.specializations = s;
    if (auto f = made.as_function())
        storage
            .functions[storage.declarations[f->index()]
                           .detail.function_record()]
            .specialization = s;
    if (auto c = made.as_class())
        storage.classes[storage.declarations[c->index()].detail.class_record()]
            .specialization = s;
    return s;
}

Type Context::dependent_specialization(
    Template of, CheckedSpan<const TemplateArgument> arguments)
{
    Optional<SpecializationIndex> s = find_specialization(of, arguments);
    /* (its record's made is the template: nothing is instantiated from
       it, and it is never defined) */
    if (!s) {
        s = add_specialization(of, arguments, of);
        storage.specializations[*s].defined = true;
    }
    return Type::dependent_specialization(storage, *s);
}

Optional<SpecializationIndex> Context::specialization_of(Class c) const
{
    return storage
        .classes[storage.declarations[c.index()].detail.class_record()]
        .specialization;
}

void Context::instantiated_from(Declaration made, Declaration pattern)
{
    const DeclarationDetail &detail = storage.declarations[made.index()].detail;
    if (made.as_function())
        storage.functions[detail.function_record()].instantiated_from =
            pattern.index();
    else if (made.as_data_member() || made.as_variable())
        storage.variables[detail.variable_record()].instantiated_from =
            pattern.index();
    else if (made.as_template())
        storage.templates[detail.template_record()].instantiated_from =
            pattern.index();
}

bool Context::begin_instantiation(Function f)
{
    Storage::FunctionRecord &record =
        storage.functions[storage.declarations[f.index()]
                              .detail.function_record()];
    if (record.instantiated)
        return false;
    record.instantiated = true;
    return true;
}

uint32_t Context::member_initializer_count(Function constructor) const
{
    return storage
        .functions[storage.declarations[constructor.index()]
                       .detail.function_record()]
        .initialized.count;
}

Declaration Context::initialized_at(Function constructor, uint32_t i) const
{
    const Storage::FunctionRecord &record =
        storage.functions[storage.declarations[constructor.index()]
                              .detail.function_record()];
    check_element(i < record.initialized.count);
    return {storage, storage.variable_lists[record.initialized.first.after(i)]};
}

Expression Context::initializer_at(Function constructor, uint32_t i) const
{
    const Storage::FunctionRecord &record =
        storage.functions[storage.declarations[constructor.index()]
                              .detail.function_record()];
    check_element(i < record.initializers.count);
    return {storage,
            storage.expression_lists[record.initializers.first.after(i)]};
}

Optional<Declaration> Context::instantiated_from(Declaration made) const
{
    const DeclarationDetail &detail = storage.declarations[made.index()].detail;
    Optional<DeclarationIndex> pattern;
    if (made.as_function())
        pattern = storage.functions[detail.function_record()].instantiated_from;
    else if (made.as_data_member() || made.as_variable())
        pattern = storage.variables[detail.variable_record()].instantiated_from;
    else if (made.as_template())
        pattern = storage.templates[detail.template_record()].instantiated_from;
    if (!pattern)
        return none_value;
    return Declaration(storage, *pattern);
}

Optional<SpecializationIndex> Context::specialization_of(Function f) const
{
    return storage
        .functions[storage.declarations[f.index()].detail.function_record()]
        .specialization;
}

Declaration Context::specialization_made(SpecializationIndex s) const
{
    return {storage, storage.specializations[s].made};
}

Template Context::specialization_of(SpecializationIndex s) const
{
    return {storage, storage.specializations[s].of};
}

CheckedSpan<const TemplateArgument>
Context::specialization_arguments(SpecializationIndex s) const
{
    Run<TemplateArgument> run = storage.specializations[s].arguments;
    if (run.count == 0)
        return {};
    return {&storage.template_arguments[run.first], run.count};
}

bool Context::specialization_defined(SpecializationIndex s) const
{
    return storage.specializations[s].defined;
}

void Context::define_specialization(SpecializationIndex s)
{
    storage.specializations[s].defined = true;
}

uint32_t Context::specialization_count() const
{
    return storage.specializations.size();
}

/* (the children's places in a record of each kind, in their order) */
void Context::expression_children(Expression e,
                                  ScratchFrame<Expression> *children) const
{
    const Storage::ExpressionRecord &r = storage.expressions[e.index()];
    const Storage::ExpressionRecord::Payload &p = r.payload;
    auto one = [&](ExpressionIndex i) {
        children->append(Expression(storage, i));
    };
    auto run = [&](Run<ExpressionIndex> list) {
        for (uint32_t i = 0; i < list.count; i++)
            one(storage.expression_lists[list.first.after(i)]);
    };
    switch (r.kind) {
    case ExpressionKind::Literal:
    case ExpressionKind::Name:
    case ExpressionKind::This:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::Enumerator:
    case ExpressionKind::ValueInitialize:
    case ExpressionKind::Assigned:
    case ExpressionKind::Noexcept:
    case ExpressionKind::SizeOf:
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::UnresolvedName:
        return;
    case ExpressionKind::LvalueToRvalue:
        one(p.lvalue_to_rvalue.glvalue);
        return;
    case ExpressionKind::Conversion:
        one(p.conversion.prvalue);
        return;
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Materialize:
    case ExpressionKind::PostIncrement:
        one(p.unary.glvalue);
        return;
    case ExpressionKind::Unary:
        one(p.unary_operation.operand);
        return;
    case ExpressionKind::Binary:
        one(p.binary.left);
        one(p.binary.right);
        return;
    case ExpressionKind::Assignment:
        one(p.assignment.object);
        one(p.assignment.operand);
        one(p.assignment.value);
        return;
    case ExpressionKind::Member:
        one(p.member.object);
        return;
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::Construct:
    case ExpressionKind::Aggregate:
        run(p.call.arguments);
        return;
    case ExpressionKind::IndirectCall:
        one(p.call_through.callee);
        run(p.call_through.arguments);
        return;
    case ExpressionKind::Logical:
    case ExpressionKind::Comma:
        one(p.sequenced.left);
        one(p.sequenced.right);
        return;
    case ExpressionKind::Conditional:
        one(p.choice.condition);
        one(p.choice.if_true);
        one(p.choice.if_false);
        return;
    case ExpressionKind::Dependent:
        run(p.dependent.operands);
        return;
    case ExpressionKind::DependentMember:
        one(p.unresolved.in.object);
        return;
    }
}

Optional<Declaration> Context::expression_declaration(Expression e) const
{
    const Storage::ExpressionRecord &r = storage.expressions[e.index()];
    switch (r.kind) {
    case ExpressionKind::Name:
        return Declaration(storage, r.payload.name.declaration);
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::Construct:
    case ExpressionKind::Aggregate:
        return Declaration(storage, r.payload.call.function);
    case ExpressionKind::Member:
        return Declaration(storage, r.payload.member.member);
    default:
        return none_value;
    }
}

Expression Context::with_children(Expression e,
                                  CheckedSpan<const Expression> children,
                                  Type type, Optional<Declaration> declaration)
{
    Storage::ExpressionRecord r = storage.expressions[e.index()];
    Storage::ExpressionRecord::Payload &p = r.payload;
    r.type = type.stored();
    if (declaration) {
        switch (r.kind) {
        case ExpressionKind::Name:
            p.name.declaration = declaration->index();
            break;
        case ExpressionKind::Call:
        case ExpressionKind::MemberCall:
        case ExpressionKind::Construct:
        case ExpressionKind::Aggregate:
            p.call.function = declaration->index();
            break;
        case ExpressionKind::Member:
            p.member.member = declaration->index();
            break;
        default:
            break;
        }
    }
    uint32_t next = 0;
    auto one = [&]() { return children[next++].index(); };
    auto rest = [&]() {
        CheckedSpan<const Expression> tail(&children[next],
                                           children.size() - next);
        next = children.size();
        if (tail.empty())
            return Run<ExpressionIndex>{};
        return listed(tail);
    };
    switch (r.kind) {
    case ExpressionKind::Literal:
    case ExpressionKind::Name:
    case ExpressionKind::This:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::Enumerator:
    case ExpressionKind::ValueInitialize:
    case ExpressionKind::Assigned:
    case ExpressionKind::Noexcept:
    case ExpressionKind::SizeOf:
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::UnresolvedName:
        break;
    case ExpressionKind::LvalueToRvalue:
        p.lvalue_to_rvalue.glvalue = one();
        break;
    case ExpressionKind::Conversion:
        p.conversion.prvalue = one();
        break;
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Materialize:
    case ExpressionKind::PostIncrement:
        p.unary.glvalue = one();
        break;
    case ExpressionKind::Unary:
        p.unary_operation.operand = one();
        break;
    case ExpressionKind::Binary:
        p.binary.left = one();
        p.binary.right = one();
        break;
    case ExpressionKind::Assignment:
        p.assignment.object = one();
        p.assignment.operand = one();
        p.assignment.value = one();
        break;
    case ExpressionKind::Member:
        p.member.object = one();
        break;
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::Construct:
    case ExpressionKind::Aggregate:
        p.call.arguments = rest();
        break;
    case ExpressionKind::IndirectCall:
        p.call_through.callee = one();
        p.call_through.arguments = rest();
        break;
    case ExpressionKind::Logical:
    case ExpressionKind::Comma:
        p.sequenced.left = one();
        p.sequenced.right = one();
        break;
    case ExpressionKind::Conditional:
        p.choice.condition = one();
        p.choice.if_true = one();
        p.choice.if_false = one();
        break;
    case ExpressionKind::Dependent:
        p.dependent.operands = rest();
        break;
    case ExpressionKind::DependentMember:
        p.unresolved.in.object = one();
        break;
    }
    check_element(next == children.size());
    r.lowering_nonconstant = false;
    return {storage, storage.expressions.append(r)};
}

FunctionParameters Context::declared_parameters(Function f) const
{
    return storage
        .functions[storage.declarations[f.index()].detail.function_record()]
        .parameters;
}

void Context::substitute_declaration(Declaration from, Declaration to)
{
    substitutions.append({.from = from.index(), .to = to.index()});
}

Optional<Declaration> Context::substituted(Declaration from,
                                           SubstitutionMark mark) const
{
    const Substituted *first = substitutions.begin() + mark.count;
    for (const Substituted *pair = substitutions.end(); pair != first;) {
        --pair;
        if (pair->from == from.index())
            return Declaration(storage, pair->to);
    }
    return none_value;
}

Context::SubstitutionMark Context::substitution_mark() const
{
    return {.next = substitutions.next(), .count = substitutions.size()};
}

void Context::instantiate_explicitly(Function f)
{
    if (!is_explicitly_instantiated(f))
        explicit_instantiations.append(f.index());
}

void Context::instantiate_elsewhere(Function f)
{
    if (!instantiated_elsewhere(f))
        elsewhere_instantiations.append(f.index());
}

bool Context::instantiated_elsewhere(Function f) const
{
    return std::ranges::find(elsewhere_instantiations, f.index()) !=
           elsewhere_instantiations.end();
}

bool Context::is_explicitly_instantiated(Function f) const
{
    return std::ranges::find(explicit_instantiations, f.index()) !=
           explicit_instantiations.end();
}

uint32_t Context::explicit_instantiation_count() const
{
    return static_cast<uint32_t>(explicit_instantiations.end() -
                                 explicit_instantiations.begin());
}

Function Context::explicit_instantiation(uint32_t i) const
{
    check_element(i < explicit_instantiation_count());
    return {storage, explicit_instantiations.begin()[i]};
}

void Context::release_substitutions(SubstitutionMark mark)
{
    substitutions.truncate(mark.next);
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
    for (auto [stored, parameter] : std::views::zip(
             storage.template_parameters.run(t.first, t.count), parameters))
        if (parameter.default_argument) {
            stored.default_argument = parameter.default_argument;
            stored.default_type = parameter.default_type;
            stored.default_value = parameter.default_value;
        }
    if (definition)
        d.defined = true;
}

Template Context::declare_member_template(Location at, Name name, Template from,
                                          Declaration pattern)
{
    const Storage::TemplateRecord &t =
        storage.templates[storage.declarations[from.index()]
                              .detail.template_record()];
    TemplateRecordIndex record =
        storage.templates.append({.templated = t.templated,
                                  .first = t.first,
                                  .count = t.count,
                                  .pattern = pattern.index()});
    DeclarationIndex declared =
        declare(name, at,
                {.detail = DeclarationDetail::template_(record),
                 .defined = true,
                 .internal = false});
    return {storage, declared};
}

Class Context::declare_class(Location at, Name name, ClassKey key)
{
    /* (its region's owner is the class: the record follows) */
    DeclarationIndex declared = declare(
        name, at,
        {.detail = DeclarationDetail::class_type(storage.classes.next()),
         .defined = false,
         .internal = false});
    storage.classes.append({.members = region(declared, ScopeKind::Class),
                            .key = key,
                            .first_base = storage.bases.next()});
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

void Context::make_bit_field(DataMember member, uint8_t width)
{
    storage
        .variables[storage.declarations[member.index()]
                       .detail.variable_record()]
        .bit_width = width;
}

bool Context::lays_out_bit_fields() const
{
    return width(FundamentalType::LongInt) == 64;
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

/* each base class subobject of `c`, by its class, depth first */
static void base_subobjects(Class c, OwnedArray<Class> &out)
{
    for (BaseClass base : c.bases()) {
        out.append(base.base);
        base_subobjects(base.base, out);
    }
}

/* [class.prop]/3: "S has at most one base class subobject of any given
   type": no class is a base of `c` along two paths */
static bool repeated_base(Class c)
{
    OwnedArray<Class> subobjects;
    base_subobjects(c, subobjects);
    for (const Class &later : subobjects)
        for (const Class &earlier : subobjects) {
            if (&earlier == &later)
                break;
            if (Declaration(earlier) == Declaration(later))
                return true;
        }
    return false;
}

/* [class.prop]/3: a standard-layout class "has the same access control
   ([class.access]) for all non-static data members", members and base
   classes of standard-layout types, "has all non-static data members and
   bit-fields in the class and its base classes first declared in the same
   class", at most one base class subobject of a type, and no base class
   of the type of its first non-static data member (M(S), its first
   member alone here); "has no virtual functions" (nor a virtual base,
   which the model has not).  Each member's and base's class is complete
   before it, so its answer is already known */
static bool standard_layout(Class c)
{
    uint8_t access = c.data_member_access();
    bool standard = (access & (access - 1)) == 0 && !c.is_polymorphic();
    bool first = true;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Type e = member->type();
        while (auto array = e.as_array())
            e = array->element();
        auto inner = e.unqualified().as_class();
        if (inner)
            standard = standard && inner->is_standard_layout();
        if (inner && first)
            for (BaseClass base : c.bases())
                if (Declaration(base.base) == Declaration(*inner) ||
                    base.base.derives_from(*inner))
                    standard = false;
        first = false;
    }
    /* (the classes with non-static data members: itself, and each base
       that is not empty) */
    uint32_t with_members = 0;
    if (access)
        with_members++;
    for (BaseClass base : c.bases()) {
        standard = standard && base.base.is_standard_layout();
        if (!base.base.is_empty())
            with_members++;
    }
    return standard && with_members <= 1 && !repeated_base(c);
}

void Context::add_base(Class derived, Class base, MemberAccess access,
                       Location where)
{
    Storage::ClassRecord &record =
        storage.classes[storage.declarations[derived.index()]
                            .detail.class_record()];
    /* (a class's bases are one run, made together before its members) */
    if (record.base_count == 0)
        record.first_base = storage.bases.next();
    /* [class.virtual]/1: a class that inherits a virtual function is
       polymorphic; its virtual table begins with its primary base's */
    if (record.base_count == 0 && base.is_polymorphic()) {
        record.polymorphic = true;
        record.vtable_functions = base.vtable_functions();
    }
    storage.bases.append(
        {.base = base.index(), .where = where, .access = access, .offset = 0});
    record.base_count++;
}

void Context::define_class(Class defined)
{
    storage.declarations[defined.index()].defined = true;
    storage.classes[storage.declarations[defined.index()].detail.class_record()]
        .standard_layout = standard_layout(defined);
    lay_out(defined);
    /* [class.default.ctor]/3: "A default constructor is trivial if ... for
       all the non-static data members of its class that are of class type
       (or array thereof), each such class has a trivial default
       constructor" (/3.3, its own default member initializers, comes as
       they are analysed) */
    /* /3.2: "all the direct base classes of its class have trivial
       default constructors" */
    Storage::ClassRecord &record =
        storage.classes[storage.declarations[defined.index()]
                            .detail.class_record()];
    for (BaseClass base : defined.bases())
        record.nontrivial_default_constructor =
            record.nontrivial_default_constructor ||
            !base.base.has_trivial_default_constructor();
    /* [class.default.ctor]/3.1, [class.copy.ctor]/11.1: "its class has no
       virtual functions"; [class.dtor]/8: a virtual destructor is not
       trivial (made by make_destructor) */
    if (record.polymorphic) {
        record.nontrivial_default_constructor = true;
        record.nontrivial_copy = true;
    }
    for (Declaration d : defined.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Type type = member->type();
        while (auto array = type.as_array())
            type = array->element();
        auto inner = type.as_class();
        record.nontrivial_default_constructor =
            record.nontrivial_default_constructor ||
            (inner && !inner->has_trivial_default_constructor());
        /* [class.copy.ctor]/11.3, [class.dtor]/8.3: a member's (a copy
       constructor "selected" is the declared one or the implicit one) */
        record.nontrivial_copy =
            record.nontrivial_copy || (inner && inner->has_nontrivial_copy());
        record.nontrivial_destructor =
            record.nontrivial_destructor ||
            (inner && inner->has_nontrivial_destructor());
    }
    /* [class.copy.ctor]/11.2, [class.dtor]/8.2: a base's */
    for (BaseClass base : defined.bases()) {
        record.nontrivial_copy =
            record.nontrivial_copy || base.base.has_nontrivial_copy();
        record.nontrivial_destructor = record.nontrivial_destructor ||
                                       base.base.has_nontrivial_destructor();
    }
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
/* [abi:class-types]: a subobject of class `placed` at offset zero would
   share it with an empty base there of a related type (the same, a base
   of it, or one derived from it): Itanium moves it, the model does not
   lay it out */
static bool overlaps_empty(const OwnedArray<Class> &empty_at_zero, Class placed)
{
    bool overlaps = false;
    for (const Class &empty : empty_at_zero)
        overlaps = overlaps || Declaration(empty) == Declaration(placed) ||
                   placed.derives_from(empty) || empty.derives_from(placed);
    return overlaps;
}

void Context::lay_out(Class c)
{
    bool union_ = c.key() == ClassKey::Union;
    /* (in bits: a bit-field ends within a byte) */
    uint64_t data_bits = 0;
    uint32_t alignment = 1;
    /* [abi:class-types]: "If C is a dynamic class type: ... If C has
       no primary base class, allocate the virtual table pointer for C at
       offset zero, and set sizeof(C), align(C), and dsize(C) to the
       appropriate values for a pointer" */
    if (c.is_polymorphic() && !c.primary_base()) {
        data_bits = 64;
        alignment = 8;
    }
    /* [abi:class-types]: the non-virtual bases first, in declaration
       order: an empty one at offset zero, another at the data size
       rounded up to its alignment, which then grows by its data size
       (dsize: a base's tail padding is reused unless it is a POD for
       layout).  An empty base that a subobject of a related type at
       offset zero would move is not laid out (the model refuses it) */
    OwnedArray<Class> empty_at_zero;
    BaseIndex at =
        storage.classes[storage.declarations[c.index()].detail.class_record()]
            .first_base;
    for (BaseClass base : c.bases()) {
        BaseRecord &record = storage.bases[at];
        at = at.after(1);
        /* (a base the model did not lay out leaves this one unlaid too) */
        if (base.base.alignment() == 0)
            return;
        alignment = std::max(alignment, base.base.alignment());
        if (base.base.is_empty()) {
            if (overlaps_empty(empty_at_zero, base.base))
                return;
            empty_at_zero.append(base.base);
            record.offset = 0;
            continue;
        }
        uint64_t offset = ((data_bits + 7) / 8 + base.base.alignment() - 1) /
                          base.base.alignment() * base.base.alignment();
        if (offset == 0 && overlaps_empty(empty_at_zero, base.base))
            return;
        record.offset = offset;
        data_bits = (offset + base.base.data_size()) * 8;
    }
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        auto placed = layout(member->type());
        if (!placed)
            return;
        Storage::VariableRecord &record =
            storage.variables[storage.declarations[member->index()]
                                  .detail.variable_record()];
        alignment = std::max(alignment, placed->alignment);
        /* [abi:class-types]: a bit-field "is allocated starting at the
           next available bit" when it fits in a unit of its type's size
           aligned to it, else at the next such unit (its width is at most
           its type's: [class.bit]) */
        if (uint8_t width = member->bit_width()) {
            uint64_t unit = placed->size * 8;
            uint64_t start = 0;
            if (!union_)
                start = data_bits;
            if (start / unit != (start + width - 1) / unit)
                start = (start + unit - 1) / unit * unit;
            uint64_t unit_start = start / unit * unit;
            record.value = unit_start / 8;
            record.bit_shift = static_cast<uint8_t>(start - unit_start);
            data_bits = std::max(data_bits, start + width);
            continue;
        }
        uint64_t offset = 0;
        if (!union_)
            offset = ((data_bits + 7) / 8 + placed->alignment - 1) /
                     placed->alignment * placed->alignment;
        Type element = member->type();
        while (auto array = element.as_array())
            element = array->element();
        if (auto inner = element.as_class();
            inner && offset == 0 && overlaps_empty(empty_at_zero, *inner))
            return;
        record.value = offset;
        data_bits = std::max(data_bits, (offset + placed->size) * 8);
    }
    uint64_t data_size = (data_bits + 7) / 8;
    uint64_t size = (data_size + alignment - 1) / alignment * alignment;
    if (!size)
        size = alignment;
    Storage::ClassRecord &record =
        storage.classes[storage.declarations[c.index()].detail.class_record()];
    record.size = size;
    record.alignment = alignment;
    /* [abi:class-types] "POD for the purpose of layout": C++03's POD, an
       aggregate of no base class, no private or protected non-static data
       member, no default member initializer, its members' classes PODs */
    bool pod = c.bases().empty() &&
               (c.data_member_access() &
                ~static_cast<uint8_t>(MemberAccess::Public)) == 0 &&
               c.has_trivial_default_constructor();
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Type element = member->type();
        while (auto array = element.as_array())
            element = array->element();
        if (auto inner = element.as_class())
            pod = pod && inner->is_pod_for_layout();
    }
    record.pod_for_layout = pod;
    record.data_size = data_size;
    if (pod)
        record.data_size = size;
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
