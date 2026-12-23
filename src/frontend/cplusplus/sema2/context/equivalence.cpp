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

#include "equivalence.h"

namespace cplusplus::sema2
{

Equivalence both(Equivalence a, Equivalence b)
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

/* the region around the parameters of the declaration `region` is in */
static Scope outside_declaration(Scope region)
{
    Scope outside = region;
    while (outside.is_template_parameters() ||
           outside.kind() == ScopeKind::FunctionParameters) {
        auto enclosing = outside.enclosing();
        if (!enclosing)
            return outside;
        outside = *enclosing;
    }
    return outside;
}

static Equivalence equivalent_operands(const Context &context, Expression a,
                                       Expression b)
{
    if (a.operand_count() != b.operand_count())
        return Equivalence::Different;
    Equivalence result = Equivalence::Same;
    for (uint32_t i = 0; i < a.operand_count(); i++)
        result = both(result, equivalent(context, a.operand(i), b.operand(i)));
    return result;
}

/* one template's parameter and another's in the same place: of the same
   depth, or of the two depths compared (Context::equivalent_depths) */
static Equivalence equivalent_positions(const Context &context,
                                        TemplateParameterPosition a,
                                        TemplateParameterPosition b)
{
    if (context.equivalent_depths && a.depth == context.equivalent_depths->a &&
        b.depth == context.equivalent_depths->b)
        b.depth = a.depth;
    if (context.equivalent_by_index && !a.pack && !b.pack)
        b.depth = a.depth;
    return same_if(a == b);
}

Equivalence equivalent(const Context &context, Expression a, Expression b)
{
    /* (/5: "would satisfy the one-definition rule": the same tokens,
       parentheses too) */
    if (a.kind() != b.kind() || a.parentheses() != b.parentheses())
        return Equivalence::Different;
    Equivalence types = equivalent(context, a.type(), b.type());
    if (types == Equivalence::Different)
        return types;
    switch (a.kind()) {
    case ExpressionKind::Literal:
        return both(types, same_if(a.value() == b.value()));
    case ExpressionKind::TemplateParameterValue:
        return both(types, equivalent_positions(context, a.template_parameter(),
                                                b.template_parameter()));
    case ExpressionKind::Name:
        return both(types, same_if(a.declaration() == b.declaration() ||
                                   same_parameter(a.named(), b.named())));
    case ExpressionKind::Enumerator:
    case ExpressionKind::MemberAddress:
        return both(types, same_if(a.declaration() == b.declaration()));
    case ExpressionKind::Binary:
        if (a.binary_operator() != b.binary_operator())
            return Equivalence::Different;
        return both(types, equivalent_operands(context, a, b));
    case ExpressionKind::Unary:
        if (a.unary_operator() != b.unary_operator())
            return Equivalence::Different;
        return both(types, equivalent_operands(context, a, b));
    case ExpressionKind::Conversion:
    case ExpressionKind::LvalueToRvalue:
        return both(types, equivalent_operands(context, a, b));
    case ExpressionKind::Dependent:
        if (a.dependent_form() != b.dependent_form() ||
            a.dependent_operator() != b.dependent_operator())
            return Equivalence::Different;
        return both(types, equivalent_operands(context, a, b));
    /* (a template-id: its template and arguments, as a type) */
    case ExpressionKind::VariableTemplateId:
        return both(types, equivalent(context, a.written_variable_type(),
                                      b.written_variable_type()));
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Materialize:
    case ExpressionKind::Comma:
    case ExpressionKind::Conditional:
    case ExpressionKind::IndirectCall:
    case ExpressionKind::This:
    case ExpressionKind::BracedList:
        return both(types, equivalent_operands(context, a, b));
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::Member:
    case ExpressionKind::Construct:
    case ExpressionKind::Aggregate:
        if (a.kind() == ExpressionKind::Aggregate &&
            a.written_clauses() != b.written_clauses())
            return Equivalence::Different;
        return both(both(types, same_if(a.declaration() == b.declaration())),
                    equivalent_operands(context, a, b));
    case ExpressionKind::Noexcept:
        return both(types, equivalent(context, a.operand(), b.operand()));
    case ExpressionKind::SizeOf: {
        auto ma = a.measured_operand();
        auto mb = b.measured_operand();
        if (a.measures_alignment() != b.measures_alignment() ||
            a.counts_pack() != b.counts_pack() ||
            a.counted_pack() != b.counted_pack() ||
            ma.has_value() != mb.has_value())
            return Equivalence::Different;
        if (a.counted_pack())
            return both(types, same_if(a.value() == b.value()));
        if (ma)
            return equivalent(context, *ma, *mb);
        return equivalent(context, a.measured_type(), b.measured_type());
    }
    case ExpressionKind::TypeTrait: {
        if (a.trait() != b.trait() || a.trait_arity() != b.trait_arity())
            return Equivalence::Different;
        if (a.trait_operand().has_value() != b.trait_operand().has_value())
            return Equivalence::Different;
        if (a.trait_operand())
            types = equivalent(context, *a.trait_operand(), *b.trait_operand());
        for (uint32_t i = 0; i < a.trait_arity(); i++)
            types = both(types, equivalent(context, a.trait_argument(i),
                                           b.trait_argument(i)));
        return types;
    }
    /* [temp.over.link]/5: "looked up", an unresolved name is the same
       where its scope is: the parameters' regions of two declarations
       differ, the one around them does not */
    case ExpressionKind::UnresolvedName: {
        if (!(a.unresolved_name() == b.unresolved_name()))
            return Equivalence::Different;
        if (outside_declaration(a.unresolved_scope()) ==
            outside_declaration(b.unresolved_scope()))
            return types;
        return both(types, Equivalence::Unknown);
    }
    case ExpressionKind::DependentMember:
        if (!(a.unresolved_name() == b.unresolved_name()) ||
            a.is_dependent_arrow() != b.is_dependent_arrow())
            return Equivalence::Different;
        return both(types, equivalent(context, a.dependent_object(),
                                      b.dependent_object()));
    case ExpressionKind::DependentScopeName:
        if (!(a.unresolved_name() == b.unresolved_name()))
            return Equivalence::Different;
        return both(types, equivalent(context, a.scoped_qualifier(),
                                      b.scoped_qualifier()));
    case ExpressionKind::Logical:
        if (a.is_logical_and() != b.is_logical_and())
            return Equivalence::Different;
        return both(types, both(equivalent(context, a.left(), b.left()),
                                equivalent(context, a.right(), b.right())));
    default:
        return Equivalence::Unknown;
    }
}

/* [temp.over.link]/6: a template template-parameter's name is its
   position, as another parameter's */
static Equivalence equivalent_templates(Template a, Template b)
{
    if (Declaration(a) == Declaration(b))
        return Equivalence::Same;
    auto pa = a.parameter_position();
    auto pb = b.parameter_position();
    return same_if(pa && pb && *pa == *pb);
}

static Equivalence equivalent_arguments(const Context &context,
                                        Specialization a, Specialization b)
{
    if (a.argument_count() != b.argument_count())
        return Equivalence::Different;
    Equivalence result = Equivalence::Same;
    for (uint32_t i = 0; i < a.argument_count(); i++)
        result =
            both(result, equivalent(context, a.argument(i), b.argument(i)));
    return result;
}

Equivalence equivalent(const Context &context, Type a, Type b)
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
    auto named_a = a.as_template_parameter();
    auto named_b = b.as_template_parameter();
    if (named_a && named_b)
        return equivalent_positions(context, *named_a, *named_b);
    if (auto pa = a.as_pointer()) {
        auto pb = b.as_pointer();
        if (!pb)
            return Equivalence::Different;
        return equivalent(context, pa->pointee(), pb->pointee());
    }
    if (auto ma = a.as_member_pointer()) {
        auto mb = b.as_member_pointer();
        if (!mb)
            return Equivalence::Different;
        return both(equivalent(context, ma->class_type(), mb->class_type()),
                    equivalent(context, ma->member_type(), mb->member_type()));
    }
    if (auto ra = a.as_reference()) {
        auto rb = b.as_reference();
        if (!rb || ra->is_lvalue() != rb->is_lvalue())
            return Equivalence::Different;
        return equivalent(context, ra->referred(), rb->referred());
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
            bounds =
                equivalent(context, context.expression(aa->dependent_bound()),
                           context.expression(ab->dependent_bound()));
        return both(bounds, equivalent(context, aa->element(), ab->element()));
    }
    if (auto fa = a.as_function_type()) {
        auto fb = b.as_function_type();
        if (!fb || !(fa->qualifiers() == fb->qualifiers()))
            return Equivalence::Different;
        if (fa->qualifiers().dependent_noexcept &&
            equivalent(context, context.expression(fa->dependent_exception()),
                       context.expression(fb->dependent_exception())) !=
                Equivalence::Same)
            return Equivalence::Different;
        Equivalence result =
            equivalent(context, fa->return_type(), fb->return_type());
        auto pb = fb->parameter_types().begin();
        auto end = fb->parameter_types().end();
        for (Type pa : fa->parameter_types()) {
            if (pb == end)
                return Equivalence::Different;
            result = both(result, equivalent(context, pa, *pb));
            ++pb;
        }
        if (pb != end)
            return Equivalence::Different;
        return result;
    }
    if (auto aa = a.as_atomic()) {
        auto ab = b.as_atomic();
        if (!ab)
            return Equivalence::Different;
        return equivalent(context, aa->value(), ab->value());
    }
    if (a.is_dependent_bit_int()) {
        if (!b.is_dependent_bit_int() ||
            a.bit_int_expression_unsigned() != b.bit_int_expression_unsigned())
            return Equivalence::Different;
        return equivalent(context,
                          context.expression(a.bit_int_width_expression()),
                          context.expression(b.bit_int_width_expression()));
    }
    if (auto va = a.as_vector()) {
        auto vb = b.as_vector();
        if (!vb || va->is_extended() != vb->is_extended() ||
            va->has_dependent_size() != vb->has_dependent_size())
            return Equivalence::Different;
        Equivalence sizes = same_if(va->lanes() == vb->lanes());
        if (va->has_dependent_size())
            sizes =
                equivalent(context, context.expression(va->dependent_size()),
                           context.expression(vb->dependent_size()));
        return both(sizes, equivalent(context, va->element(), vb->element()));
    }
    /* (b of a form a is not) */
    if (b.is_dependent_bit_int() || b.as_atomic() || b.as_vector() ||
        b.as_pointer() || b.as_member_pointer() || b.as_reference() ||
        b.as_array() || b.as_function_type() || a.as_template_parameter() ||
        b.as_template_parameter())
        return Equivalence::Different;
    /* [temp.dep.type]: typename Q::name, Q and the name */
    auto na = a.as_dependent_name();
    auto nb = b.as_dependent_name();
    if (na && nb) {
        if (!(na->name == nb->name) || na->keyword != nb->keyword ||
            na->arguments.has_value() != nb->arguments.has_value())
            return Equivalence::Different;
        Equivalence result = equivalent(context, na->qualifier, nb->qualifier);
        if (na->arguments)
            result = both(result,
                          equivalent_arguments(
                              context, context.specialization(*na->arguments),
                              context.specialization(*nb->arguments)));
        return result;
    }
    /* [ext:clang_type_traits]: the same transformation of one type */
    auto ta = a.as_transformation();
    auto tb = b.as_transformation();
    if (ta && tb && ta->which == tb->which)
        return equivalent(context, ta->operand, tb->operand);
    if (ta || tb)
        return Equivalence::Different;
    auto ea = a.as_pack_expansion();
    auto eb = b.as_pack_expansion();
    if (ea && eb)
        return equivalent(context, *ea, *eb);
    if (ea || eb)
        return Equivalence::Different;
    /* [ext:clang_pack_indexing]: the same element of the same pack */
    auto ia = a.as_pack_indexed();
    auto ib = b.as_pack_indexed();
    if (ia && ib) {
        Equivalence index =
            equivalent(context, context.expression(a.pack_index()),
                       context.expression(b.pack_index()));
        if (index != Equivalence::Same)
            return index;
        return equivalent(context, *ia, *ib);
    }
    auto da = a.as_dependent_decltype();
    auto db = b.as_dependent_decltype();
    if (da && db) {
        return equivalent(context, context.expression(*da),
                          context.expression(*db));
    }
    if (da || db)
        return Equivalence::Different;
    auto sa = a.as_dependent_specialization();
    auto sb = b.as_dependent_specialization();
    if (static_cast<bool>(na) != static_cast<bool>(nb) ||
        static_cast<bool>(sa) != static_cast<bool>(sb))
        return Equivalence::Different;
    if (!sa)
        return Equivalence::Unknown;
    Specialization xa = context.specialization(*sa);
    Specialization xb = context.specialization(*sb);
    return both(equivalent_templates(xa.of(), xb.of()),
                equivalent_arguments(context, xa, xb));
}

Equivalence equivalent(const Context &context, TemplateArgument a,
                       TemplateArgument b)
{
    if (a.kind != b.kind || a.expansion != b.expansion)
        return Equivalence::Different;
    if (a.kind == TemplateArgumentKind::Type ||
        a.kind == TemplateArgumentKind::DependentTemplate)
        return equivalent(context, context.bound_type(a.type),
                          context.bound_type(b.type));
    if (a.kind == TemplateArgumentKind::Value)
        return same_if(a == b);
    if (a.kind == TemplateArgumentKind::Template)
        return equivalent_templates(context.named_template(a),
                                    context.named_template(b));
    if (a.kind == TemplateArgumentKind::Pack)
        return equivalent_arguments(context, context.elements(a),
                                    context.elements(b));
    return equivalent(context, context.expression(*a.dependent),
                      context.expression(*b.dependent));
}

} // namespace cplusplus::sema2
