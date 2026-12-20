/*
 * model.cpp: the model's handles, read from storage.
 */
#include "storage.h"
#include "../model/scope.h"

namespace cplusplus::sema2
{

Type Expression::type() const
{
    return home->expressions[slot].type;
}

ValueCategory Expression::category() const
{
    return home->expressions[slot].category;
}

ExpressionKind Expression::kind() const
{
    return home->expressions[slot].kind;
}

Declaration Expression::named() const
{
    return Declaration(*home,
                       static_cast<uint32_t>(home->expressions[slot].value));
}

Expression Expression::operand() const
{
    return Expression(*home,
                      static_cast<uint32_t>(home->expressions[slot].value));
}

Function Expression::called() const
{
    return Function(*home,
                    static_cast<uint32_t>(home->expressions[slot].value));
}

uint32_t Expression::argument_count() const
{
    return home->expressions[slot].count;
}

Expression Expression::argument(uint32_t i) const
{
    const Storage::ExpressionRecord &e = home->expressions[slot];
    check_element(i < e.count);
    return Expression(*home, home->expression_lists[e.first + i]);
}

Location Expression::where() const
{
    return home->expressions[slot].where;
}

StatementKind Statement::kind() const
{
    return home->statements[slot].kind;
}

Location Statement::where() const
{
    return home->statements[slot].where;
}

Optional<Expression> Statement::operand() const
{
    Optional<uint32_t> operand = home->statements[slot].operand;
    if (!operand)
        return none_value;
    return Expression(*home, *operand);
}

uint32_t Statement::statement_count() const
{
    return home->statements[slot].count;
}

Variable Statement::variable(uint32_t i) const
{
    const Storage::StatementRecord &s = home->statements[slot];
    check_element(i < s.count);
    return Variable(*home, home->statement_lists[s.first + i]);
}

Statement Statement::statement(uint32_t i) const
{
    const Storage::StatementRecord &s = home->statements[slot];
    check_element(i < s.count);
    return Statement(*home, home->statement_lists[s.first + i]);
}

DeclarationKind Declaration::kind() const
{
    return home->declarations[slot].kind;
}

Name Declaration::name() const
{
    return home->declarations[slot].name;
}

Location Declaration::where() const
{
    return home->declarations[slot].where;
}

bool Declaration::is_defined() const
{
    return home->declarations[slot].defined;
}

Optional<Function> Declaration::as_function() const
{
    if (kind() != DeclarationKind::Function)
        return none_value;
    return Function(*home, slot);
}

Scope Declaration::scope() const
{
    return Scope(*home, home->declarations[slot].scope);
}

Optional<Namespace> Declaration::as_namespace() const
{
    if (kind() != DeclarationKind::Namespace)
        return none_value;
    return Namespace(*home, slot);
}

Optional<Variable> Declaration::as_variable() const
{
    if (kind() != DeclarationKind::Variable)
        return none_value;
    return Variable(*home, slot);
}

/* an entity's own record */
static const Storage::FunctionRecord &function_record(const Storage &storage,
                                                      uint32_t declaration)
{
    return storage.functions[storage.declarations[declaration].detail];
}

static const Storage::VariableRecord &variable_record(const Storage &storage,
                                                      uint32_t declaration)
{
    return storage.variables[storage.declarations[declaration].detail];
}

Type Function::return_type() const
{
    return function_record(*home, slot).return_type;
}

ParameterList Function::parameters() const
{
    return ParameterList(*home, function_record(*home, slot).parameters);
}

ParameterList Function::definition_parameters() const
{
    return ParameterList(*home,
                         function_record(*home, slot).definition_parameters);
}

Optional<Scope> Function::parameter_scope() const
{
    Optional<uint32_t> scope = function_record(*home, slot).parameter_scope;
    if (!scope)
        return none_value;
    return Scope(*home, *scope);
}

Parameter ParameterList::Iterator::operator*() const
{
    return home->parameters[at];
}

bool operator==(ParameterList a, ParameterList b)
{
    if (a.list.count != b.list.count || a.list.variadic != b.list.variadic)
        return false;
    ParameterList::Iterator other = b.begin();
    for (Parameter parameter : a) {
        if (!(parameter.type == (*other).type))
            return false;
        ++other;
    }
    return true;
}

Optional<Statement> Function::body() const
{
    Optional<uint32_t> body = function_record(*home, slot).body;
    if (!body)
        return none_value;
    return Statement(*home, *body);
}

Optional<Class> Function::member_of() const
{
    auto owner = scope().owner();
    if (!owner)
        return none_value;
    return owner->as_class();
}

ConstexprKind Function::constexpr_kind() const
{
    return function_record(*home, slot).constexpr_kind;
}

bool Variable::is_constexpr() const
{
    return variable_record(*home, slot).constexpr_;
}

StorageDuration Variable::storage_duration() const
{
    return variable_record(*home, slot).duration;
}

bool Declaration::has_internal_linkage() const
{
    return home->declarations[slot].internal;
}

bool Function::is_main() const
{
    return function_record(*home, slot).main;
}

Type Variable::type() const
{
    return variable_record(*home, slot).type;
}

Optional<Expression> Variable::initializer() const
{
    Optional<uint32_t> initializer = variable_record(*home, slot).initializer;
    if (!initializer)
        return none_value;
    return Expression(*home, *initializer);
}

uint64_t Expression::value() const
{
    return home->expressions[slot].value;
}

bool Scope::is_global() const
{
    return !home->scopes[slot].enclosing;
}

bool Scope::is_template_parameters() const
{
    return kind() == ScopeKind::TemplateParameters;
}

bool Scope::is_block() const
{
    return kind() == ScopeKind::Block ||
           kind() == ScopeKind::FunctionParameters;
}

ScopeKind Scope::kind() const
{
    return home->scopes[slot].kind;
}

Optional<Scope> Scope::enclosing() const
{
    Optional<uint32_t> e = home->scopes[slot].enclosing;
    if (!e)
        return none_value;
    return Scope(*home, *e);
}

Optional<Declaration> Scope::owner() const
{
    Optional<uint32_t> o = home->scopes[slot].owner;
    if (!o)
        return none_value;
    return Declaration(*home, *o);
}

Optional<Declaration> Scope::find(Name name) const
{
    for (Declaration d : *this)
        if (d.name() == name)
            return d;
    return none_value;
}

Scope::Members Scope::begin() const
{
    return Members(home, home->scopes[slot].first);
}

Scope::Members Scope::end() const
{
    return Members(home, none_value);
}

Declaration Scope::Members::operator*() const
{
    return Declaration(*home, *at);
}

Scope::Members &Scope::Members::operator++()
{
    at = home->declarations[*at].next;
    return *this;
}

Scope Namespace::members() const
{
    return Scope(*home,
                 home->namespaces[home->declarations[slot].detail].members);
}

bool Namespace::is_inline() const
{
    return home->namespaces[home->declarations[slot].detail].inline_;
}

Optional<Template> Declaration::as_template() const
{
    if (kind() != DeclarationKind::Template)
        return none_value;
    return Template(*home, slot);
}

static const Storage::TemplateRecord &template_record(const Storage &storage,
                                                      uint32_t declaration)
{
    return storage.templates[storage.declarations[declaration].detail];
}

DeclarationKind Template::templated() const
{
    return template_record(*home, slot).templated;
}

uint32_t Template::parameter_count() const
{
    return template_record(*home, slot).count;
}

TemplateParameter Template::parameter(uint32_t i) const
{
    const Storage::TemplateRecord &t = template_record(*home, slot);
    check_element(i < t.count);
    return home->template_parameters[t.first + i];
}

Optional<Class> Declaration::as_class() const
{
    if (kind() != DeclarationKind::Class)
        return none_value;
    return Class(*home, slot);
}

Optional<DataMember> Declaration::as_data_member() const
{
    if (kind() != DeclarationKind::DataMember)
        return none_value;
    return DataMember(*home, slot);
}

Scope Class::members() const
{
    return Scope(*home, home->classes[home->declarations[slot].detail].members);
}

ClassKey Class::key() const
{
    return home->classes[home->declarations[slot].detail].key;
}

Type DataMember::type() const
{
    return variable_record(*home, slot).type;
}

Optional<TemplateParameterKind> Declaration::as_template_parameter() const
{
    if (kind() != DeclarationKind::TemplateParameter)
        return none_value;
    return static_cast<TemplateParameterKind>(home->declarations[slot].detail);
}

Optional<Type> Declaration::as_type_alias() const
{
    if (kind() != DeclarationKind::TypeAlias)
        return none_value;
    return variable_record(*home, slot).type;
}

Type Type::of_class(Declaration declared)
{
    Type type;
    type.class_ = declared;
    return type;
}

Optional<Class> Type::as_class() const
{
    if (!class_)
        return none_value;
    return class_->as_class();
}

bool Type::is_complete() const
{
    if (auto c = as_class())
        return c->is_defined();
    return !is_void();
}

} // namespace cplusplus::sema2
