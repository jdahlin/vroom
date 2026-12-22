/*
 * [temp.over.link]/5: "Two expressions involving template parameters are
 * considered equivalent if two function definitions containing the
 * expressions would satisfy the one-definition rule"; two function
 * templates' signatures are compared by it ([temp.over.link]/7).
 *
 * A template parameter's type is its position ([temp.over.link]/5: names
 * do not matter), so types without dependent expressions are equivalent
 * exactly when they are the same type; the dependent expressions inside
 * (a template argument, an array bound) are compared node by node.  Forms
 * not compared yet are neither equivalent nor different: their
 * declaration is refused, never guessed.
 */

#include "templates.h"

namespace cplusplus::sema2
{

static Equivalence both(Equivalence a, Equivalence b)
{
    if (a == Equivalence::Different || b == Equivalence::Different)
        return Equivalence::Different;
    if (a == Equivalence::Unknown || b == Equivalence::Unknown)
        return Equivalence::Unknown;
    return Equivalence::Same;
}

static Equivalence same_if(bool same)
{
    if (same)
        return Equivalence::Same;
    return Equivalence::Different;
}

/* [temp.over.link]/5: a function parameter's name does not matter, its
   position does */
static bool same_parameter(Declaration a, Declaration b)
{
    if (!a.as_variable() || !b.as_variable() ||
        a.scope().kind() != ScopeKind::FunctionParameters ||
        b.scope().kind() != ScopeKind::FunctionParameters)
        return false;
    auto other = b.scope().begin();
    for (Declaration parameter : a.scope()) {
        if (parameter == a)
            return other != b.scope().end() && *other == b;
        if (other == b.scope().end())
            return false;
        ++other;
    }
    return false;
}

Equivalence TemplateRules::equivalent_operands(Expression a, Expression b)
{
    if (a.operand_count() != b.operand_count())
        return Equivalence::Different;
    Equivalence result = Equivalence::Same;
    for (uint32_t i = 0; i < a.operand_count(); i++)
        result = both(result, equivalent(a.operand(i), b.operand(i)));
    return result;
}

Equivalence TemplateRules::equivalent(Expression a, Expression b)
{
    if (a.kind() != b.kind())
        return Equivalence::Different;
    Equivalence types = equivalent(a.type(), b.type());
    if (types == Equivalence::Different)
        return types;
    switch (a.kind()) {
    case ExpressionKind::Literal:
        return both(types, same_if(a.value() == b.value()));
    case ExpressionKind::TemplateParameterValue:
        return both(types,
                    same_if(a.template_parameter() == b.template_parameter()));
    case ExpressionKind::Name:
        return both(types, same_if(a.declaration() == b.declaration() ||
                                   same_parameter(a.named(), b.named())));
    case ExpressionKind::Enumerator:
    case ExpressionKind::MemberAddress:
        return both(types, same_if(a.declaration() == b.declaration()));
    case ExpressionKind::Binary:
        if (a.binary_operator() != b.binary_operator())
            return Equivalence::Different;
        return both(types, equivalent_operands(a, b));
    case ExpressionKind::Unary:
        if (a.unary_operator() != b.unary_operator())
            return Equivalence::Different;
        return both(types, equivalent_operands(a, b));
    case ExpressionKind::Conversion:
    case ExpressionKind::LvalueToRvalue:
        return both(types, equivalent_operands(a, b));
    case ExpressionKind::Dependent:
        if (a.dependent_form() != b.dependent_form() ||
            a.dependent_operator() != b.dependent_operator())
            return Equivalence::Different;
        return both(types, equivalent_operands(a, b));
    /* (a template-id: its template and arguments, as a type) */
    case ExpressionKind::VariableTemplateId:
        return both(types, equivalent(a.written_variable_type(),
                                      b.written_variable_type()));
    case ExpressionKind::Logical:
        if (a.is_logical_and() != b.is_logical_and())
            return Equivalence::Different;
        return both(types, both(equivalent(a.left(), b.left()),
                                equivalent(a.right(), b.right())));
    case ExpressionKind::Conditional:
    case ExpressionKind::Indirection:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Comma:
        return both(types, equivalent_operands(a, b));
    case ExpressionKind::Call: {
        if (!(a.called() == b.called()) ||
            a.arguments().size() != b.arguments().size())
            return Equivalence::Different;
        Equivalence result = types;
        auto other = b.arguments().begin();
        for (Expression argument : a.arguments()) {
            result = both(result, equivalent(argument, *other));
            ++other;
        }
        return result;
    }
    case ExpressionKind::This:
        return types;
    /* /5: "Two lambda-expressions are never considered equivalent." */
    case ExpressionKind::Lambda:
        return Equivalence::Different;
    case ExpressionKind::Noexcept:
        return both(types, equivalent_operands(a, b));
    case ExpressionKind::Member:
        return both(types,
                    both(same_if(a.accessed_member() == b.accessed_member()),
                         equivalent(a.object(), b.object())));
    case ExpressionKind::SizeOf:
        if (a.measures_alignment() != b.measures_alignment())
            return Equivalence::Different;
        return both(equivalent(a.measured_type(), b.measured_type()),
                    equivalent(a.measured_operand(), b.measured_operand()));
    case ExpressionKind::TypeTrait: {
        if (a.trait() != b.trait() || a.trait_arity() != b.trait_arity())
            return Equivalence::Different;
        Equivalence result = types;
        for (uint32_t i = 0; i < a.trait_arity(); i++)
            result = both(result,
                          equivalent(a.trait_argument(i), b.trait_argument(i)));
        return result;
    }
    /* (looked up alike: both declarations are in one scope) */
    case ExpressionKind::UnresolvedName:
        return both(types, same_if(a.unresolved_name() == b.unresolved_name() &&
                                   a.unresolved_qualified() ==
                                       b.unresolved_qualified()));
    case ExpressionKind::DependentMember:
        if (!(a.unresolved_name() == b.unresolved_name()) ||
            a.is_dependent_arrow() != b.is_dependent_arrow())
            return Equivalence::Different;
        return both(types,
                    equivalent(a.dependent_object(), b.dependent_object()));
    case ExpressionKind::DependentScopeName:
        if (!(a.unresolved_name() == b.unresolved_name()))
            return Equivalence::Different;
        return equivalent(a.scoped_qualifier(), b.scoped_qualifier());
    default:
        return Equivalence::Unknown;
    }
}

Equivalence TemplateRules::equivalent(Type a, Type b)
{
    if (a == b)
        return Equivalence::Same;
    if (!a.is_dependent() || !b.is_dependent() ||
        !(a.qualifiers() == b.qualifiers()))
        return Equivalence::Different;
    /* (an array's qualifiers are its elements', [basic.type.qualifier]/3) */
    if (!a.as_array())
        a = a.unqualified();
    if (!b.as_array())
        b = b.unqualified();
    if (auto pa = a.as_pointer()) {
        auto pb = b.as_pointer();
        if (!pb)
            return Equivalence::Different;
        return equivalent(pa->pointee(), pb->pointee());
    }
    if (auto ma = a.as_member_pointer()) {
        auto mb = b.as_member_pointer();
        if (!mb)
            return Equivalence::Different;
        return both(equivalent(ma->class_type(), mb->class_type()),
                    equivalent(ma->member_type(), mb->member_type()));
    }
    if (auto ra = a.as_reference()) {
        auto rb = b.as_reference();
        if (!rb || ra->is_lvalue() != rb->is_lvalue())
            return Equivalence::Different;
        return equivalent(ra->referred(), rb->referred());
    }
    if (auto aa = a.as_array()) {
        auto ab = b.as_array();
        if (!ab || aa->has_dependent_bound() != ab->has_dependent_bound())
            return Equivalence::Different;
        Equivalence bounds =
            same_if(aa->has_bound() == ab->has_bound() &&
                    (!aa->has_bound() || aa->has_dependent_bound() ||
                     aa->bound() == ab->bound()));
        if (aa->has_dependent_bound())
            bounds = equivalent(context.expression(aa->dependent_bound()),
                                context.expression(ab->dependent_bound()));
        return both(bounds, equivalent(aa->element(), ab->element()));
    }
    if (auto va = a.as_vector()) {
        auto vb = b.as_vector();
        if (!vb || va->is_extended() != vb->is_extended() ||
            va->has_dependent_size() != vb->has_dependent_size())
            return Equivalence::Different;
        Equivalence sizes = same_if(va->lanes() == vb->lanes());
        if (va->has_dependent_size())
            sizes = equivalent(context.expression(va->dependent_size()),
                               context.expression(vb->dependent_size()));
        return both(sizes, equivalent(va->element(), vb->element()));
    }
    if (auto fa = a.as_function_type()) {
        auto fb = b.as_function_type();
        if (!fb || !(fa->qualifiers() == fb->qualifiers()))
            return Equivalence::Different;
        Equivalence result = equivalent(fa->return_type(), fb->return_type());
        auto pb = fb->parameter_types().begin();
        auto end = fb->parameter_types().end();
        for (Type pa : fa->parameter_types()) {
            if (pb == end)
                return Equivalence::Different;
            result = both(result, equivalent(pa, *pb));
            ++pb;
        }
        if (pb != end)
            return Equivalence::Different;
        return result;
    }
    /* (b of a form a is not) */
    if (b.as_vector() || b.as_pointer() || b.as_member_pointer() ||
        b.as_reference() || b.as_array() || b.as_function_type() ||
        a.as_template_parameter() || b.as_template_parameter())
        return Equivalence::Different;
    /* [temp.dep.type]: typename Q::name, Q and the name */
    auto ta = a.as_transformation();
    auto tb = b.as_transformation();
    if (static_cast<bool>(ta) != static_cast<bool>(tb))
        return Equivalence::Different;
    if (ta && ta->which != tb->which)
        return Equivalence::Different;
    if (ta)
        return equivalent(ta->operand, tb->operand);
    auto na = a.as_dependent_name();
    auto nb = b.as_dependent_name();
    if (na && nb) {
        if (!(na->name == nb->name))
            return Equivalence::Different;
        return equivalent(na->qualifier, nb->qualifier);
    }
    auto sa = a.as_dependent_specialization();
    auto sb = b.as_dependent_specialization();
    if (static_cast<bool>(na) != static_cast<bool>(nb) ||
        static_cast<bool>(sa) != static_cast<bool>(sb))
        return Equivalence::Different;
    if (!sa)
        return Equivalence::Unknown;
    Specialization xa = context.specialization(*sa);
    Specialization xb = context.specialization(*sb);
    if (!(Declaration(xa.of()) == Declaration(xb.of())) ||
        xa.argument_count() != xb.argument_count())
        return Equivalence::Different;
    Equivalence result = Equivalence::Same;
    for (uint32_t i = 0; i < xa.argument_count(); i++)
        result = both(result, equivalent(xa.argument(i), xb.argument(i)));
    return result;
}

Equivalence TemplateRules::equivalent(TemplateArgument a, TemplateArgument b)
{
    if (a.kind != b.kind || a.expansion != b.expansion)
        return Equivalence::Different;
    if (a.kind == TemplateArgumentKind::Type)
        return equivalent(context.bound_type(a.type),
                          context.bound_type(b.type));
    if (a.kind == TemplateArgumentKind::Value)
        return same_if(a == b);
    return equivalent(context.expression(*a.dependent),
                      context.expression(*b.dependent));
}

bool TemplateRules::equivalent_parameters(Template a, Template b)
{
    if (a.parameter_count() != b.parameter_count())
        return false;
    for (uint32_t i = 0; i < a.parameter_count(); i++)
        if (a.parameter(i).kind != b.parameter(i).kind ||
            a.parameter(i).pack != b.parameter(i).pack)
            return false;
    return true;
}

/* [temp.over.link]/7: "Two function templates are equivalent if they are
   declared in the same scope, have the same name, have equivalent
   template-heads, and have return types, parameter lists, and trailing
   requires-clauses (if any) that are equivalent"; /6: a template-head's
   parameters by kind and pack (a non-type parameter's type is int) */
Equivalence TemplateRules::equivalent(Template a, Template b)
{
    if (!equivalent_parameters(a, b))
        return Equivalence::Different;
    Optional<Declaration> pa = a.pattern();
    Optional<Declaration> pb = b.pattern();
    if (!pa || !pb || !pa->as_function() || !pb->as_function())
        return Equivalence::Different;
    Function fa = *pa->as_function();
    Function fb = *pb->as_function();
    return equivalent(FunctionSignature{.returns = fa.declared_return_type(),
                                        .parameters = fa.parameters(),
                                        .constraints = a.constraints()},
                      FunctionSignature{.returns = fb.declared_return_type(),
                                        .parameters = fb.parameters(),
                                        .constraints = b.constraints()});
}

/* [temp.over.link]/6: "if either template-head has a requires-clause,
   they both have requires-clauses and the corresponding
   constraint-expressions are equivalent" (the joined constraints, then
   the trailing requires-clause apart, /7) */
Equivalence TemplateRules::equivalent(const TemplateConstraints &a,
                                      const TemplateConstraints &b)
{
    Equivalence result = equivalent(a.joined, b.joined);
    result = both(result, equivalent(a.requires_clause, b.requires_clause));
    return both(result, equivalent(a.trailing, b.trailing));
}

Equivalence TemplateRules::equivalent(Optional<Expression> a,
                                      Optional<Expression> b)
{
    if (a.has_value() != b.has_value())
        return Equivalence::Different;
    if (!a)
        return Equivalence::Same;
    return equivalent(*a, *b);
}

Equivalence TemplateRules::equivalent(const FunctionSignature &a,
                                      const FunctionSignature &b)
{
    if (a.parameters.size() != b.parameters.size() ||
        a.parameters.variadic() != b.parameters.variadic() ||
        !(a.parameters.object_qualifiers() ==
          b.parameters.object_qualifiers()) ||
        !a.parameters.same_conditions(b.parameters))
        return Equivalence::Different;
    Equivalence result = equivalent(a.returns, b.returns);
    result = both(result, equivalent(a.constraints, b.constraints));
    auto other = b.parameters.begin();
    /* ([dcl.fct]/5: "any top-level cv-qualifiers modifying a parameter type
       are deleted when forming the function type") */
    for (Parameter parameter : a.parameters) {
        result = both(result, equivalent(parameter.type.unqualified(),
                                         (*other).type.unqualified()));
        ++other;
    }
    return result;
}

} // namespace cplusplus::sema2
