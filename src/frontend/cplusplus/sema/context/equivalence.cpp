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
module;

#include <algorithm>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema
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

/* whether `a` and `b` are declared in the same place of their scopes */
static bool same_position(Declaration a, Declaration b)
{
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

/* [temp.over.link]/5: a function parameter's name, or a
   requirement-parameter's, does not matter, its position does */
static bool same_parameter(const Context &context, Declaration a, Declaration b)
{
    if (!a.as_variable() || !b.as_variable())
        return false;
    for (auto r = context.equivalent_requirements; r; r = r->outer)
        if (a.scope() == r->a && b.scope() == r->b)
            return same_position(a, b);
    return a.scope().kind() == ScopeKind::FunctionParameters &&
           b.scope().kind() == ScopeKind::FunctionParameters &&
           same_position(a, b);
}

/* the region around the parameters of the declaration `region` is in (a
   block: a requires-expression's, the only one of a declaration's) */
static Scope outside_declaration(Scope region)
{
    Scope outside = region;
    while (outside.is_template_parameters() ||
           outside.kind() == ScopeKind::FunctionParameters ||
           outside.kind() == ScopeKind::Block) {
        auto enclosing = outside.enclosing();
        if (!enclosing)
            return outside;
        outside = *enclosing;
    }
    return outside;
}

/* the first declaration of `name` that a lookup from `region` outwards
   meets, none when it meets none */
static Optional<Declaration> looked_up(const Context &context, Scope region,
                                       Name name)
{
    for (Optional<Scope> s = region; s; s = s->enclosing())
        if (auto first = context.lookup_in(*s, name).first())
            return first;
    return none_value;
}

static Equivalence equivalent_arguments(const Context &context,
                                        Specialization a, Specialization b);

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

/* [expr.prim.req]: the local parameters' types, then each requirement, the
   parameters' names standing for their positions */
static Equivalence equivalent_requires(const Context &context, Expression a,
                                       Expression b)
{
    ParameterList pa = context.parameter_list(a.requirement_parameters());
    ParameterList pb = context.parameter_list(b.requirement_parameters());
    if (pa.size() != pb.size())
        return Equivalence::Different;
    Context::RequirementScopes scopes{.a = a.requirement_scope(),
                                      .b = b.requirement_scope(),
                                      .outer = context.equivalent_requirements};
    Restore<Optional<const Context::RequirementScopes &>> compared(
        context.equivalent_requirements, context.equivalent_requirements);
    context.equivalent_requirements = scopes;
    Equivalence result = Equivalence::Same;
    auto other = pb.begin();
    for (Parameter parameter : pa) {
        result =
            both(result, equivalent(context, parameter.type, (*other).type));
        ++other;
    }
    return both(result, equivalent_operands(context, a, b));
}

/* [impl.clang] `{ E };`, with no noexcept and no return-type-requirement,
   asserts what `E;` does, and clang takes the two for one */
static RequirementKind asserted_kind(Expression requirement)
{
    RequirementKind kind = requirement.requirement_kind();
    if (kind == RequirementKind::Compound &&
        !requirement.requirement_noexcept() &&
        !requirement.requirement_constraint())
        return RequirementKind::Simple;
    return kind;
}

/* [expr.prim.req]/1: a requirement of one kind, with what it asserts */
static Equivalence equivalent_requirement(const Context &context, Expression a,
                                          Expression b)
{
    if (asserted_kind(a) != asserted_kind(b) ||
        a.operand_count() != b.operand_count())
        return Equivalence::Different;
    if (a.requirement_kind() == RequirementKind::Type)
        return equivalent(context, a.requirement_type(), b.requirement_type());
    if (asserted_kind(a) == RequirementKind::Compound &&
        a.requirement_noexcept() != b.requirement_noexcept())
        return Equivalence::Different;
    return equivalent_operands(context, a, b);
}

static Equivalence equivalent_string(const Context &context, Expression a,
                                     Expression b)
{
    StringUnits x = a.string_units();
    StringUnits y = b.string_units();
    if (x.count != y.count)
        return Equivalence::Different;
    for (uint32_t i = 0; i < x.count; i++)
        if (context.code_unit(x, i) != context.code_unit(y, i))
            return Equivalence::Different;
    return Equivalence::Same;
}

static Equivalence equivalent_overloads(const Context &context, Expression a,
                                        Expression b)
{
    if (a.overload_count() != b.overload_count() ||
        a.overload_address() != b.overload_address() ||
        a.overload_arguments().has_value() !=
            b.overload_arguments().has_value())
        return Equivalence::Different;
    for (uint32_t i = 0; i < a.overload_count(); i++)
        if (!(a.overload(i) == b.overload(i)))
            return Equivalence::Different;
    if (!a.overload_arguments())
        return Equivalence::Same;
    return equivalent_arguments(
        context, context.specialization(*a.overload_arguments()),
        context.specialization(*b.overload_arguments()));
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
    if (context.equivalent_by_index && a.pack == b.pack)
        b.depth = a.depth;
    return same_if(a == b);
}

/* [ext:clang_vla]: `e` without the evaluation of its types' bounds */
static Expression without_bounds(Expression e)
{
    while (e.kind() == ExpressionKind::Comma &&
           e.left().kind() == ExpressionKind::VariableBound)
        e = e.right();
    return e;
}

Equivalence equivalent(const Context &context, Expression a, Expression b)
{
    /* (/5: "would satisfy the one-definition rule": the same tokens,
       parentheses too) */
    if (context.equivalent_to_substituted) {
        a = without_bounds(a);
        b = without_bounds(b);
    }
    if (a.kind() != b.kind() || (a.parentheses() != b.parentheses() &&
                                 !context.equivalent_to_substituted))
        return Equivalence::Different;
    Equivalence types = equivalent(context, a.type(), b.type());
    if (types == Equivalence::Different)
        return types;
    switch (a.kind()) {
    case ExpressionKind::Literal:
        return both(types, same_if(a.value() == b.value()));
    case ExpressionKind::TemplateParameterValue:
        /* (as deduction tells `i` from `(i)`) */
        if (a.is_parameter_alone() != b.is_parameter_alone())
            return Equivalence::Different;
        return both(types, equivalent_positions(context, a.template_parameter(),
                                                b.template_parameter()));
    case ExpressionKind::Name:
        return both(types,
                    same_if(a.declaration() == b.declaration() ||
                            same_parameter(context, a.named(), b.named())));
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
    /* /5: the casts written are other tokens, though they convert alike
       (static_cast<T>(e), (T)e, T(e)) */
    case ExpressionKind::Conversion:
        if (a.written_cast() != b.written_cast())
            return Equivalence::Different;
        return both(types, equivalent_operands(context, a, b));
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::ConstantProbe:
    case ExpressionKind::BitCast:
    case ExpressionKind::OffsetOf:
    case ExpressionKind::MemberPointerAccess:
    case ExpressionKind::PostIncrement:
    case ExpressionKind::VectorElement:
    case ExpressionKind::DynamicCast:
    case ExpressionKind::Throw:
        return both(types, equivalent_operands(context, a, b));
    case ExpressionKind::Assignment:
        if (a.compound_operator().has_value() !=
                b.compound_operator().has_value() ||
            (a.compound_operator() &&
             *a.compound_operator() != *b.compound_operator()))
            return Equivalence::Different;
        return both(types, equivalent_operands(context, a, b));
    /* (leaves: what they are is their type) */
    case ExpressionKind::Assigned:
    case ExpressionKind::ValueInitialize:
        return types;
    case ExpressionKind::StringLiteral:
        return both(types, equivalent_string(context, a, b));
    case ExpressionKind::VectorOperation:
        if (a.vector_operator() != b.vector_operator())
            return Equivalence::Different;
        return both(types, equivalent_operands(context, a, b));
    case ExpressionKind::Designated: {
        DesignatedElement x = a.designator();
        DesignatedElement y = b.designator();
        if (!(x.member == y.member) || x.first != y.first || x.last != y.last ||
            x.array != y.array || x.direct != y.direct)
            return Equivalence::Different;
        return both(types, equivalent_operands(context, a, b));
    }
    case ExpressionKind::Property:
        return both(both(types, same_if(a.declaration() == b.declaration())),
                    equivalent_operands(context, a, b));
    case ExpressionKind::New:
        if (a.new_form().placement != b.new_form().placement ||
            a.new_form().written != b.new_form().written ||
            a.new_form().global != b.new_form().global ||
            a.element_count().has_value() != b.element_count().has_value())
            return Equivalence::Different;
        return both(types, equivalent_operands(context, a, b));
    case ExpressionKind::Delete:
        if (a.delete_form().array != b.delete_form().array ||
            a.delete_form().global != b.delete_form().global)
            return Equivalence::Different;
        return both(types, equivalent_operands(context, a, b));
    case ExpressionKind::Destroy:
        return both(both(types, equivalent(context, a.destroyed_type(),
                                           b.destroyed_type())),
                    equivalent_operands(context, a, b));
    case ExpressionKind::TypeId:
        if (a.identified_object().has_value() !=
                b.identified_object().has_value() ||
            a.identifies_guid() != b.identifies_guid())
            return Equivalence::Different;
        if (a.identified_object())
            return both(types, equivalent_operands(context, a, b));
        return both(types, equivalent(context, a.identified_type(),
                                      b.identified_type()));
    case ExpressionKind::OverloadSet:
        return both(types, equivalent_overloads(context, a, b));
    case ExpressionKind::Requires:
        return both(types, equivalent_requires(context, a, b));
    case ExpressionKind::Requirement:
        return equivalent_requirement(context, a, b);
    /* /5: "Two lambda-expressions are never considered equivalent." */
    case ExpressionKind::Lambda:
    case ExpressionKind::BlockLiteral:
        return Equivalence::Different;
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
    /* (what was evaluated in its place: a requires-expression with no
       dependent requirement, too) */
    case ExpressionKind::Constant:
    case ExpressionKind::Noexcept:
        return both(types, equivalent(context, a.operand(), b.operand()));
    case ExpressionKind::SizeOf: {
        auto ma = a.measured_operand();
        auto mb = b.measured_operand();
        if (a.measures_alignment() != b.measures_alignment() ||
            a.counts_pack() != b.counts_pack() ||
            a.counted_pack() != b.counted_pack() ||
            a.captured_pack().has_value() != b.captured_pack().has_value() ||
            ma.has_value() != mb.has_value())
            return Equivalence::Different;
        if (auto captured = a.captured_pack())
            return equivalent_arguments(
                context, context.specialization(*captured),
                context.specialization(*b.captured_pack()));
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
       differ, the one around them does not (a template-id's arguments are
       its type's) */
    case ExpressionKind::UnresolvedName: {
        if (!(a.unresolved_name() == b.unresolved_name()))
            return Equivalence::Different;
        if (outside_declaration(a.unresolved_scope()) ==
            outside_declaration(b.unresolved_scope()))
            return types;
        /* (a member's declaration in its class and its definition outside) */
        auto one = looked_up(context, outside_declaration(a.unresolved_scope()),
                             a.unresolved_name());
        auto other =
            looked_up(context, outside_declaration(b.unresolved_scope()),
                      b.unresolved_name());
        return both(types, same_if(one.has_value() == other.has_value() &&
                                   (!one || Declaration(*one) == *other)));
    }
    /* (the name with its qualifier and template arguments) */
    case ExpressionKind::DependentMember:
        if (a.is_dependent_arrow() != b.is_dependent_arrow())
            return Equivalence::Different;
        return both(
            both(types,
                 equivalent(context, a.dependent_named(), b.dependent_named())),
            equivalent(context, a.dependent_object(), b.dependent_object()));
    case ExpressionKind::DependentScopeName:
        return both(types, equivalent(context, a.dependent_named(),
                                      b.dependent_named()));
    case ExpressionKind::Logical:
        if (a.is_logical_and() != b.is_logical_and())
            return Equivalence::Different;
        return both(types, both(equivalent(context, a.left(), b.left()),
                                equivalent(context, a.right(), b.right())));
    /* a statement's, or made where a body runs: in no signature, or not
       compared */
    case ExpressionKind::StatementExpression:
    case ExpressionKind::LabelAddress:
    case ExpressionKind::Await:
    case ExpressionKind::Caught:
    case ExpressionKind::ArrayElement:
    case ExpressionKind::Elementwise:
    case ExpressionKind::VariableBound:
    case ExpressionKind::VariableSize:
    case ExpressionKind::Forwarded:
        break;
    }
    return Equivalence::Unknown;
}

/* [temp.over.link]/6: a template template-parameter's name is its
   position, as another parameter's */
static Equivalence equivalent_templates(const Context &context, Template a,
                                        Template b)
{
    if (Declaration(a) == Declaration(b))
        return Equivalence::Same;
    auto pa = a.parameter_position();
    auto pb = b.parameter_position();
    if (!pa || !pb)
        return Equivalence::Different;
    return equivalent_positions(context, *pa, *pb);
}

static Equivalence equivalent_arguments(const Context &context,
                                        Specialization a, Specialization b)
{
    if (a.argument_count() != b.argument_count())
        return Equivalence::Different;
    Equivalence result = Equivalence::Same;
    for (uint32_t i = 0;
         i < a.argument_count() && result != Equivalence::Different; i++)
        result =
            both(result, equivalent(context, a.argument(i), b.argument(i)));
    return result;
}

static bool plainly_different(const Context &context, TemplateArgument a,
                              TemplateArgument b)
{
    if (a.kind != b.kind)
        return false;
    if (a.kind == TemplateArgumentKind::Value)
        return a.kept() != b.kept();
    return a.kind == TemplateArgumentKind::Type && !(a.type == b.type) &&
           !context.bound_type(a.type).is_dependent() &&
           !context.bound_type(b.type).is_dependent();
}

bool plainly_different(const Context &context, Specialization a,
                       CheckedSpan<const TemplateArgument> b)
{
    uint32_t count =
        std::min(a.argument_count(), static_cast<uint32_t>(b.size()));
    for (uint32_t i = 0; i < count; i++) {
        TemplateArgument mine = a.argument(i);
        /* (after an expansion, an argument's place in the other list is not
           known) */
        if (mine.expansion || b[i].expansion)
            return false;
        if (plainly_different(context, mine, b[i]))
            return true;
    }
    return false;
}

Optional<TemplateParameterPosition> bare_parameter(const Context &context,
                                                   TemplateArgument argument)
{
    if (argument.kind == TemplateArgumentKind::Pack) {
        Specialization elements = context.elements(argument);
        if (elements.argument_count() != 1 || !elements.argument(0).expansion)
            return none_value;
        argument = elements.argument(0);
    }
    if (argument.kind == TemplateArgumentKind::Template)
        return context.named_template(argument).parameter_position();
    if (argument.kind == TemplateArgumentKind::Type) {
        Type type = context.bound_type(argument.type);
        if (!(type.qualifiers() == CvQualifiers{}))
            return none_value;
        return type.as_template_parameter();
    }
    if (argument.kind != TemplateArgumentKind::Expression)
        return none_value;
    Expression e = context.expression(*argument.dependent);
    if (e.kind() != ExpressionKind::TemplateParameterValue)
        return none_value;
    return e.template_parameter();
}

/* [temp.dep.type]/1: whether `named` is the class template `c` is the
   definition of, with its own parameters for arguments; `reversed`: `named`
   is the first of the two compared */
static bool is_current_instantiation(const Context &context, Class c,
                                     Specialization named, bool reversed)
{
    auto of = c.class_template();
    if (!c.is_pattern() || !of || !(*of == named.of()) ||
        named.argument_count() != of->parameter_count())
        return false;
    for (uint32_t i = 0; i < named.argument_count(); i++) {
        auto parameter = bare_parameter(context, named.argument(i));
        if (!parameter)
            return false;
        TemplateParameterPosition own{.depth = of->depth(),
                                      .index = static_cast<uint16_t>(i),
                                      .pack = named.argument(i).kind ==
                                              TemplateArgumentKind::Pack};
        Equivalence same = equivalent_positions(context, own, *parameter);
        if (reversed)
            same = equivalent_positions(context, *parameter, own);
        if (same != Equivalence::Same)
            return false;
    }
    return true;
}

Equivalence equivalent(const Context &context, Type a, Type b)
{
    if (a == b)
        return Equivalence::Same;
    /* (one alone may be of the current instantiation, whose class is no
       dependent type here) */
    bool one_dependent = a.is_dependent() != b.is_dependent();
    if ((!a.is_dependent() && !b.is_dependent()) ||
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
        if (!vb || va->kind() != vb->kind() ||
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
        /* (`const T::x` of a T that was cv-qualified is the member T::x) */
        Equivalence result = equivalent(context, na->qualifier.unqualified(),
                                        nb->qualifier.unqualified());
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
    /* [temp.dep.type]/1: the injected-class-name is the simple-template-id
       of the template's own parameters */
    if (auto ca = a.as_class(); ca && sb)
        return same_if(is_current_instantiation(
            context, *ca, context.specialization(*sb), false));
    if (auto cb = b.as_class(); cb && sa)
        return same_if(is_current_instantiation(
            context, *cb, context.specialization(*sa), true));
    if (static_cast<bool>(na) != static_cast<bool>(nb) ||
        static_cast<bool>(sa) != static_cast<bool>(sb))
        return Equivalence::Different;
    /* [dcl.type.class.deduct]: the same template's placeholder */
    if (auto deduced = a.as_deduced_class())
        if (auto other = b.as_deduced_class())
            return equivalent_templates(context, *deduced, *other);
    if (one_dependent)
        return Equivalence::Different;
    if (!sa)
        return Equivalence::Unknown;
    Specialization xa = context.specialization(*sa);
    Specialization xb = context.specialization(*sb);
    return both(equivalent_templates(context, xa.of(), xb.of()),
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
        return equivalent_templates(context, context.named_template(a),
                                    context.named_template(b));
    if (a.kind == TemplateArgumentKind::Pack)
        return equivalent_arguments(context, context.elements(a),
                                    context.elements(b));
    return equivalent(context, context.expression(*a.dependent),
                      context.expression(*b.dependent));
}

} // namespace cplusplus::sema

} // extern "C++"
