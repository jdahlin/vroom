/*
 * substitution.cpp: [temp.inst] the substitution of a specialization's
 * template arguments into its pattern's types, expressions and
 * statements.
 *
 * A dependent node ([temp.dep]) is rebuilt by the rule that built it, on
 * the substituted operands: [temp.res]/1's two phases, the names that do
 * not depend bound where the template is defined, the others where it is
 * instantiated.  A node that does not depend is kept, or copied with the
 * children that changed (a pattern's variable is the instantiation's).
 * sema1 analysed the syntax again under a binding (sema/instantiation.cpp);
 * only its order and limits are kept (instantiation.cpp here).
 */
#include "templates.h"
#include "../../context/expression-nodes.h"
#include "../basic/name-lookup.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

/* [temp.inst]/1, [temp.deduct]/8: a type with the arguments in place;
   none for one the arguments make invalid (/11.1-/11.11: a pointer to a
   reference, a reference to void, an array of them or of functions) */
Optional<Type> Substitution::type(Type pattern)
{
    if (!pattern.is_dependent() && currents == 0)
        return pattern;
    if (pattern.form() == TypeForm::Fundamental ||
        pattern.form() == TypeForm::Enumeration)
        return pattern;
    if (pattern.form() == TypeForm::Class) {
        /* [temp.dep.type]/1: the current instantiation */
        if (auto instance = instance_of(*pattern.as_class()))
            return Type::of_class(*instance).qualified(pattern.qualifiers());
        return pattern;
    }
    if (auto function = pattern.as_function_type()) {
        if (!pattern.is_dependent())
            return pattern;
        return none_value;
    }
    if (auto array = pattern.as_array()) {
        Optional<Type> element = type(array->element());
        if (!element || element->as_reference() || element->is_void() ||
            element->as_function_type())
            return none_value;
        if (array->has_dependent_bound()) {
            auto bound =
                expression(context.expression(array->dependent_bound()));
            if (!bound)
                return none_value;
            auto value = InitializationRules(context).constant_value(*bound);
            if (!value || !*value)
                return none_value;
            /* [dcl.array]/1: "its value shall be greater than zero" */
            if (**value == 0 || **value > UINT32_MAX)
                return none_value;
            return context.array_of(*element, static_cast<uint32_t>(**value));
        }
        if (array->has_bound())
            return context.array_of(*element, array->bound());
        return context.array_of(*element, none_value);
    }
    CvQualifiers cv = pattern.qualifiers();
    Type unqualified = pattern.unqualified();
    if (auto position = unqualified.as_template_parameter()) {
        Optional<TemplateArgument> found = argument(*position);
        if (!found)
            return pattern;
        const TemplateArgument &argument = *found;
        if (argument.kind != TemplateArgumentKind::Type)
            return none_value;
        Type argument_type = context.bound_type(argument.type);
        /* [dcl.ref]/1: "Cv-qualified references are ill-formed except
           when the cv-qualifiers are introduced through the use of a
           typedef-name ([dcl.typedef], [temp.param]) or decltype-specifier
           ([dcl.type.decltype]), in which case the cv-qualifiers are
           ignored"; [dcl.fct]/7 a function type's likewise */
        if (argument_type.as_reference() || argument_type.as_function_type())
            return argument_type;
        /* (of an array, its elements', [basic.type.qualifier]/3) */
        return context.qualified(argument_type, cv);
    }
    if (auto pointer = unqualified.as_pointer()) {
        Optional<Type> pointee = type(pointer->pointee());
        if (!pointee || pointee->as_reference())
            return none_value;
        return context.pointer_to(*pointee).qualified(cv);
    }
    if (auto reference = pattern.as_reference()) {
        Optional<Type> referred = type(reference->referred());
        if (!referred || referred->is_void())
            return none_value;
        /* [dcl.ref]/6: reference collapsing */
        return context.reference_to(*referred, reference->is_lvalue());
    }
    if (auto specialization = unqualified.as_dependent_specialization()) {
        Optional<Type> made = specialization_type(*specialization);
        if (!made)
            return none_value;
        return made->qualified(cv);
    }
    /* (a function type's parameters, a dependent expression's type: not
       yet) */
    return none_value;
}

/* [temp.dep.type]/9.6: a dependent simple-template-id's class, its
   arguments substituted ([temp.arg.nontype]/2: a value converted to its
   parameter's type then) */
bool Substitution::substituted_arguments(SpecializationIndex written,
                                         ScratchFrame<TemplateArgument> &made)
{
    /* (each read again: a specialization made below appends to their
       table) */
    uint32_t count = context.specialization_arguments(written).size();
    for (uint32_t i = 0; i < count; i++) {
        TemplateArgument argument =
            context.specialization_arguments(written)[i];
        if (argument.kind == TemplateArgumentKind::Value) {
            made.append(argument);
            continue;
        }
        Optional<Type> substituted = type(context.bound_type(argument.type));
        if (!substituted)
            return false;
        if (argument.kind == TemplateArgumentKind::Type) {
            made.append(TemplateArgument::of_type(*substituted));
            continue;
        }
        auto value = expression(context.expression(*argument.dependent));
        if (!value)
            return false;
        InitializationRules initialization(context);
        auto converted = initialization.copy_initialize(*substituted, *value);
        if (!converted)
            return false;
        auto constant = initialization.constant_value(*converted);
        if (!constant || !*constant)
            return false;
        made.append(TemplateArgument::of_value(*substituted, **constant));
    }
    return true;
}

Optional<Type> Substitution::specialization_type(SpecializationIndex written)
{
    /* [temp.mem]/1: a member template of the current instantiation is the
       instance's */
    Template of = context.specialization_of(written);
    if (auto mapped = declaration(of))
        if (auto t = mapped->as_template())
            of = *t;
    ScratchFrame<TemplateArgument> made(context.scratch);
    if (!substituted_arguments(written, made))
        return none_value;
    /* (an argument of a parameter this substitution leaves: still
       dependent, [temp.dep.type]/9.6) */
    for (TemplateArgument argument : made)
        if (context.is_dependent(argument))
            return context.dependent_specialization(of, made.span());
    auto instance = TemplateRules(context).class_specialization(of, made.span(),
                                                                of.where());
    if (!instance)
        return none_value;
    return Type::of_class(*instance);
}

Optional<FunctionParameters> Substitution::parameters(Function pattern)
{
    FunctionParameters declared = context.declared_parameters(pattern);
    FunctionParameters made = context.parameters_start();
    made.variadic = declared.variadic;
    made.non_throwing = declared.non_throwing;
    made.object_cv = declared.object_cv;
    for (Parameter parameter : pattern.parameters()) {
        Optional<Type> substituted = type(parameter.type);
        if (!substituted) {
            context.drop_parameters(made);
            return none_value;
        }
        context.add_parameter(made, {.type = *substituted,
                                     .where = parameter.where,
                                     .name = parameter.name});
    }
    return made;
}

Analysed<Expression> Substitution::expression(Expression pattern)
{
    Location at = pattern.where();
    switch (pattern.kind()) {
    case ExpressionKind::TemplateParameterValue: {
        /* [temp.param]/8: a non-type parameter names its argument's
           value, a prvalue */
        TemplateParameterPosition position = pattern.template_parameter();
        Optional<TemplateArgument> found = argument(position);
        if (!found)
            return pattern;
        const TemplateArgument &argument = *found;
        if (argument.kind != TemplateArgumentKind::Value)
            return context.ill_formed(at, "temp.arg.nontype",
                                      "a type for a non-type parameter");
        Type value_type = context.bound_type(argument.type);
        LiteralCategory category = LiteralCategory::Integer;
        if (value_type.fundamental_type() == FundamentalType::Bool)
            category = LiteralCategory::Boolean;
        return new (context)
            LiteralExpression(at, value_type, argument.value(), category);
    }
    case ExpressionKind::SizeOf: {
        /* [temp.dep.constexpr]/3: measured again, of the substituted type
           or operand */
        if (!pattern.measured_type().is_dependent())
            return pattern;
        Optional<Expression> measured;
        Optional<Type> operand;
        if (auto e = pattern.measured_operand()) {
            auto made = expression(*e);
            if (!made)
                return made.failure();
            measured = *made;
            operand = made->type();
        } else {
            operand = type(pattern.measured_type());
        }
        if (!operand)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        return ExpressionRules(context).measure(
            at, at, pattern.measures_alignment(), *operand, measured);
    }
    case ExpressionKind::Name: {
        /* the pattern's parameter or local variable is the
           instantiation's */
        Declaration named = pattern.named();
        if (auto renamed = context.substituted(named, mark))
            if (auto variable = renamed->as_variable())
                return new (context) VariableName(at, *variable);
        if (currents == 0)
            return pattern;
        break;
    }
    case ExpressionKind::UnresolvedName:
        return context.not_yet(at, "temp.dep.candidate",
                               "a dependent name outside a call");
    default:
        break;
    }
    ScratchFrame<Expression> children(context.scratch);
    context.expression_children(pattern, &children);
    ScratchFrame<Expression> substituted(context.scratch);
    bool changed = false;
    /* (a call's callee, unresolved or a dependent member access, is
       looked up by the call) */
    bool call = pattern.kind() == ExpressionKind::Dependent &&
                pattern.dependent_form() == DependentForm::Call;
    for (Expression child : children) {
        if (child.kind() == ExpressionKind::UnresolvedName ||
            (child.kind() == ExpressionKind::DependentMember && call &&
             substituted.empty())) {
            substituted.append(child);
            continue;
        }
        auto made = expression(child);
        if (!made)
            return made.failure();
        changed = changed || !(*made == child);
        substituted.append(*made);
    }
    if (pattern.kind() == ExpressionKind::Dependent ||
        pattern.kind() == ExpressionKind::DependentMember)
        return dependent(pattern, substituted.span());
    /* (a node of the current instantiation: its type and the member it
       names are the specialization's) */
    Optional<Declaration> named = context.expression_declaration(pattern);
    Optional<Declaration> renamed;
    if (named)
        renamed = declaration(*named);
    Optional<Type> made_type = type(pattern.type());
    if (!made_type)
        return context.not_yet(at, "temp.inst",
                               "this expression's type instantiated");
    bool same_declaration = !named || *renamed == *named;
    /* [temp.inst]/4: a member function of the specialization the pattern
       calls is used, its definition instantiated */
    if (!same_declaration)
        if (auto function = renamed->as_function())
            if (Checked defined = TemplateRules(context).define(*function);
                !defined)
                return defined.failure();
    if (!changed && same_declaration && *made_type == pattern.type())
        return pattern;
    return context.with_children(pattern, substituted.span(), *made_type,
                                 renamed);
}

Optional<Class> Substitution::instance_of(Declaration pattern) const
{
    for (uint32_t i = 0; i < currents; i++)
        if (pattern == Declaration(*from_classes[i]))
            return to_classes[i];
    return none_value;
}

Optional<Declaration> Substitution::declaration(Declaration from)
{
    if (auto renamed = context.substituted(from, mark))
        return renamed;
    auto owner = from.scope().owner();
    if (!owner)
        return from;
    Optional<Class> instance = instance_of(*owner);
    if (!instance)
        return from;
    for (Declaration member : instance->members())
        if (auto origin = context.instantiated_from(member))
            if (*origin == from)
                return member;
    return from;
}

/* [temp.dep.expr]: the operation of a dependent node, analysed on its
   substituted operands by its own rule */
Analysed<Expression>
Substitution::dependent(Expression pattern,
                        CheckedSpan<const Expression> operands)
{
    Location at = pattern.where();
    ExpressionRules expressions(context);
    if (pattern.kind() == ExpressionKind::DependentMember) {
        auto member = dependent_member(pattern);
        if (!member)
            return member.failure();
        return expressions.member_expression(*member);
    }
    uint8_t op = pattern.dependent_operator();
    switch (pattern.dependent_form()) {
    case DependentForm::Binary:
        return expressions.binary_values(at, static_cast<BinaryOperator>(op),
                                         operands[0], operands[1]);
    case DependentForm::Unary:
        if (operands[0].type().as_class())
            return context.not_yet(at, "over.match.oper",
                                   "an operator of a class operand in an "
                                   "instantiation");
        return expressions.unary_values(at, static_cast<UnaryOperator>(op),
                                        operands[0]);
    case DependentForm::Assignment: {
        Optional<BinaryOperator> compound;
        if (op != 0)
            compound = static_cast<BinaryOperator>(op - 1);
        return expressions.assignment_values(at, compound, operands[0],
                                             operands[1]);
    }
    case DependentForm::Increment:
        return expressions.increment_values(at, op, operands[0]);
    case DependentForm::Subscript:
        return expressions.subscript_values(at, operands[0], operands[1]);
    case DependentForm::AddressOf:
    case DependentForm::Indirection:
        return expressions.address_or_indirection(
            at, pattern.dependent_form() == DependentForm::Indirection,
            operands[0]);
    case DependentForm::Cast: {
        /* [expr.cast], [expr.type.conv]/2, the named casts: the cast
           written, to the substituted type */
        Optional<Type> to = type(pattern.type());
        if (!to)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        return expressions.explicit_conversion(
            at, *to, operands[0],
            static_cast<WrittenCast>(pattern.dependent_operator()));
    }
    case DependentForm::Construct: {
        /* [dcl.init]/17.6.2, /16.3: T(args) direct-initialized */
        if (pattern.dependent_operator() != 0)
            return context.not_yet(at, "temp.inst", "T{args} instantiated");
        Optional<Type> destination = type(pattern.type());
        if (!destination)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Variable, .place = at});
        ScratchFrame<Expression> given(context.scratch);
        for (Expression operand : operands)
            given.append(operand);
        if (auto c = destination->as_class())
            return initialization.construct(SyntaxElement(), at, *c, given);
        if (given.empty())
            return initialization.value_initialize(*destination, at);
        if (given.size() != 1)
            return context.ill_formed(at, "dcl.init",
                                      "excess elements in scalar "
                                      "initializer");
        return initialization.copy_initialize(*destination, given[0]);
    }
    case DependentForm::Initialize: {
        Optional<Type> destination = type(pattern.type());
        if (!destination)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        InitializedEntity::Kind kind = InitializedEntity::Kind::Variable;
        if (static_cast<InitializedEntity::Kind>(
                pattern.dependent_operator()) ==
            InitializedEntity::Kind::Return)
            kind = InitializedEntity::Kind::Return;
        InitializationRules initialization(context,
                                           {.kind = kind, .place = at});
        return initialization.copy_initialize(*destination, operands[0]);
    }
    case DependentForm::Call: {
        /* [temp.dep.candidate]: "the usual lookup rules ... from the
           template definition context" and argument-dependent lookup from
           both contexts (the instantiation's: the functions declared
           before the end of the translation unit, [temp.point]/7) */
        Expression callee = operands[0];
        if (callee.kind() == ExpressionKind::DependentMember) {
            auto member = dependent_member(callee);
            if (!member)
                return member.failure();
            ScratchFrame<Expression> call_arguments(context.scratch);
            for (uint32_t i = 1; i < operands.size(); i++)
                call_arguments.append(operands[i]);
            ScratchFrame<SyntaxElement> written(context.scratch);
            bool functions = !member->found.empty();
            for (Declaration d : member->found)
                functions = functions && d.as_function();
            if (!functions)
                return context.not_yet(at, "temp.dep.expr",
                                       "a dependent call of a member other "
                                       "than a function");
            return expressions.member_function_call(
                SyntaxElement(), at, member->name, member->object,
                member->found, call_arguments, written, at);
        }
        if (callee.kind() != ExpressionKind::UnresolvedName)
            return context.not_yet(at, "temp.dep.expr",
                                   "a call of a dependent callee");
        Name name = callee.unresolved_name();
        LookupResult found;
        {
            EnteredScope definition(context, callee.unresolved_scope());
            auto looked_up = NameLookup(context).unqualified(name, at);
            if (!looked_up)
                return looked_up.failure();
            found = *looked_up;
        }
        for (Declaration d : found)
            if (!d.as_function() && !d.as_template())
                return context.not_yet(at, "temp.dep.candidate",
                                       "a dependent call through an object");
        /* [temp.arg.explicit]: a template-id's explicit arguments,
           substituted */
        ScratchFrame<TemplateArgument> specified(context.scratch);
        auto explicit_ = callee.type().as_dependent_specialization();
        if (explicit_ && !substituted_arguments(*explicit_, specified))
            return context.ill_formed(at, "temp.deduct",
                                      "an explicit template argument "
                                      "invalid with the template's "
                                      "arguments");
        ScratchFrame<Expression> call_arguments(context.scratch);
        for (uint32_t i = 1; i < operands.size(); i++)
            call_arguments.append(operands[i]);
        ScratchFrame<SyntaxElement> written(context.scratch);
        Optional<CheckedSpan<const TemplateArgument>> given;
        if (explicit_)
            given = CheckedSpan<const TemplateArgument>(specified.span());
        return expressions.named_call(SyntaxElement(), at, name, found,
                                      !explicit_, call_arguments, written,
                                      none_value, given);
    }
    default:
        return context.not_yet(at, "temp.inst",
                               "this dependent expression instantiated");
    }
}

/* [temp.dep.expr]/5: E1.name, E1 substituted, the name looked up in its
   class */
Analysed<MemberLookup> Substitution::dependent_member(Expression pattern)
{
    auto object = expression(pattern.dependent_object());
    if (!object)
        return object.failure();
    return ExpressionRules(context).member_lookup(
        pattern.where(), SyntaxElement(), pattern.where(), *object,
        pattern.unresolved_name(), pattern.is_dependent_arrow());
}

/* [stmt.pre]/4: a condition contextually converted to bool, which the
   pattern left unconverted when it was dependent */
Analysed<Expression> Substitution::condition(Expression pattern)
{
    auto made = expression(pattern);
    if (!made)
        return made.failure();
    if (!pattern.is_type_dependent())
        return *made;
    auto converted =
        ExpressionRules(context).contextually_converted(pattern.where(), *made);
    if (!converted)
        return converted.failure();
    if (!*converted)
        return context.ill_formed(pattern.where(), "conv",
                                  "value of type '{}' is not contextually "
                                  "convertible to 'bool'",
                                  made->type());
    return **converted;
}

Analysed<Optional<Statement>>
Substitution::optional(Optional<Statement> pattern)
{
    if (!pattern)
        return Optional<Statement>();
    auto made = statement(*pattern);
    if (!made)
        return made.failure();
    return Optional<Statement>(*made);
}

Analysed<Optional<Expression>>
Substitution::optional(Optional<Expression> pattern)
{
    if (!pattern)
        return Optional<Expression>();
    auto made = expression(*pattern);
    if (!made)
        return made.failure();
    return Optional<Expression>(*made);
}

Analysed<Statement> Substitution::statement(Statement pattern)
{
    Location at = pattern.where();
    switch (pattern.kind()) {
    case StatementKind::Compound: {
        /* [basic.scope.block]: its own block scope */
        BlockScope block(context);
        ScratchFrame<Statement> made(context.scratch);
        for (Statement s : pattern.statements()) {
            auto one = statement(s);
            if (!one)
                return one.failure();
            made.append(*one);
        }
        return context.compound_statement(at, made);
    }
    case StatementKind::Return:
    case StatementKind::Expression: {
        auto operand = optional(pattern.operand());
        if (!operand)
            return operand.failure();
        if (pattern.kind() == StatementKind::Return)
            return context.return_statement(at, *operand);
        return context.expression_statement(at, *operand);
    }
    case StatementKind::Declaration:
        return declaration_statement(pattern);
    case StatementKind::If: {
        BlockScope block(context);
        auto init = optional(pattern.init_statement());
        if (!init)
            return init.failure();
        auto condition_made = condition(pattern.condition());
        if (!condition_made)
            return condition_made.failure();
        auto then = statement(pattern.then_statement());
        if (!then)
            return then.failure();
        auto otherwise = optional(pattern.else_statement());
        if (!otherwise)
            return otherwise.failure();
        return context.if_statement(at, *init, *condition_made, *then,
                                    *otherwise);
    }
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For: {
        BlockScope block(context);
        auto init = optional(pattern.init_statement());
        if (!init)
            return init.failure();
        Optional<Expression> loop_condition;
        if (auto written = pattern.loop_condition()) {
            auto made = condition(*written);
            if (!made)
                return made.failure();
            loop_condition = *made;
        }
        auto increment = optional(pattern.increment());
        if (!increment)
            return increment.failure();
        auto body = statement(pattern.body());
        if (!body)
            return body.failure();
        return context.loop_statement(pattern.kind(), at, *init, loop_condition,
                                      *increment, *body);
    }
    case StatementKind::Switch: {
        if (pattern.loop_condition()->is_type_dependent())
            return context.not_yet(at, "temp.inst",
                                   "a switch on a dependent condition");
        BlockScope block(context);
        auto init = optional(pattern.init_statement());
        if (!init)
            return init.failure();
        auto switched = expression(*pattern.loop_condition());
        if (!switched)
            return switched.failure();
        auto body = statement(pattern.body());
        if (!body)
            return body.failure();
        return context.loop_statement(StatementKind::Switch, at, *init,
                                      *switched, none_value, *body);
    }
    case StatementKind::Case: {
        auto labeled = statement(pattern.labeled());
        if (!labeled)
            return labeled.failure();
        return context.case_statement(at, pattern.case_value(), *labeled);
    }
    case StatementKind::Fallthrough:
    case StatementKind::Break:
    case StatementKind::Continue:
        return context.jump(pattern.kind(), at);
    }
    return context.not_yet(at, "temp.inst", "this statement instantiated");
}

/* [stmt.dcl]: the pattern's variables declared again, of their
   substituted types, with their substituted initializers */
Analysed<Statement> Substitution::declaration_statement(Statement pattern)
{
    ScratchFrame<Variable> made(context.scratch);
    for (Variable variable : pattern.variables()) {
        Optional<Type> declared = type(variable.type());
        if (!declared)
            return context.ill_formed(variable.where(), "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        Variable instance = context.declare_variable(
            variable.where(), variable.name(), *declared,
            {.duration = variable.storage_duration(),
             .constexpr_ = variable.is_constexpr(),
             .internal = false,
             .defined = true});
        rename(variable, instance);
        if (auto initializer = variable.initializer()) {
            auto value = expression(*initializer);
            if (!value)
                return value.failure();
            context.initialize_variable(instance, *value);
        } else if (declared->as_class() && variable.type().is_dependent()) {
            /* [dcl.init]/7: default-initialized by its class's default
               constructor, chosen now */
            InitializationRules initialization(
                context, {.kind = InitializedEntity::Kind::Variable,
                          .place = variable.where()});
            auto constructed = initialization.default_initialize(
                SyntaxElement(), variable.where(), *declared->as_class());
            if (!constructed)
                return constructed.failure();
            if (*constructed)
                context.initialize_variable(instance, **constructed);
        }
        made.append(instance);
    }
    return context.declaration_statement(pattern.where(), made);
}

} // namespace cplusplus::sema2
