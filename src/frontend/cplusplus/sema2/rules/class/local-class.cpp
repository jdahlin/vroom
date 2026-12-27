/*
 * local-class.cpp: [class.local] Local class declarations: which variables
 * of the enclosing function its members may name, and which members it may
 * have.
 */
#include "local-class.h"
#include "../../context/evaluation/subobject.h"
#include "../../context/expression-nodes.h"
#include "../../model/statement.h"
#include "../expression/constant-expression.h"

namespace cplusplus::sema2
{

static bool is_automatic(Variable variable)
{
    return variable.storage_duration() == StorageDuration::Automatic &&
           variable.scope().is_block();
}

bool LocalClassRules::encloses(Variable variable) const
{
    Scope of = variable.scope();
    for (Optional<Scope> s = context.scope(); s && !(*s == of);
         s = s->enclosing())
        /* (a closure type's: [expr.prim.lambda.capture]) */
        if (s->kind() == ScopeKind::Class &&
            !s->owner()->as_class()->is_closure())
            return true;
    return false;
}

/* a default argument is analysed, and `variable` is not of a lambda in it */
bool LocalClassRules::outside_default_argument(Variable variable) const
{
    if (!context.within.in_default_argument ||
        !context.within.default_argument_of)
        return context.within.in_default_argument;
    for (Optional<Scope> s = variable.scope(); s; s = s->enclosing())
        if (*s == *context.within.default_argument_of)
            return false;
    return true;
}

Failed LocalClassRules::odr_used(Location at, Variable variable)
{
    /* [dcl.fct.default]/7: "A local variable cannot be odr-used in a
       default argument." */
    if (context.within.in_default_argument)
        return context.ill_formed(at, "dcl.fct.default",
                                  "default argument references local variable "
                                  "'{}' of enclosing function",
                                  variable.name());
    Failed failed = variable_used(at, variable);
    if (!(variable.name() == Name(0)))
        context.note(variable.where(), "'{}' declared here", variable.name());
    return failed;
}

Failed LocalClassRules::variable_used(Location at, Variable variable)
{
    auto function = variable.scope().function();
    /* (an anonymous union's object) */
    if (variable.name() == Name(0) || !function)
        return context.ill_formed(at, "class.local",
                                  "reference to local variable '' declared in "
                                  "enclosing function");
    const char *what = "variable";
    if (variable.binding())
        what = "binding";
    return context.ill_formed(at, "class.local",
                              "reference to local {} '{}' declared in "
                              "enclosing function '{}'",
                              what, variable.name(), function->name());
}

Checked LocalClassRules::named(Location at, Variable variable)
{
    if (context.within.unevaluated || !is_automatic(variable) ||
        variable.scope() == context.scope())
        return done;
    if (!outside_default_argument(variable) && !encloses(variable))
        return done;
    /* (`const T`: known of the instantiation) */
    if (variable.is_constexpr() && has_mutable(variable.type())) {
        (void)odr_used(at, variable);
        return done;
    }
    if (variable.is_potentially_constant() ||
        (variable.type().is_dependent() && variable.type().is_const()))
        return done;
    /* [expr.const]/4: a reference is usable in constant expressions when its
       initializer is a constant expression: not one to an automatic object */
    if (!constant_reference(variable))
        (void)odr_used(at, variable);
    return done;
}

Optional<Expression> LocalClassRules::constant_reference(Variable variable)
{
    auto initializer = variable.initializer();
    if (!variable.type().as_reference() || !initializer ||
        !is_automatic(variable) || !encloses(variable))
        return none_value;
    Expression object = *initializer;
    for (;;) {
        if (object.kind() == ExpressionKind::Member)
            object = object.object();
        else if (object.kind() == ExpressionKind::Conversion)
            object = object.operand();
        else
            break;
    }
    auto named = Optional<Variable>();
    if (object.kind() == ExpressionKind::Name)
        named = object.named().as_variable();
    if (named && is_automatic(*named))
        return none_value;
    auto value = ConstantExpressionRules(context).evaluate(
        *initializer, ConstantExpressionRules::Report::Nothing);
    if (!value || !*value)
        return none_value;
    return initializer;
}

Checked LocalClassRules::static_data_member(Location at, Name name, Class of,
                                            const char *key)
{
    /* [class.static.data]/2: "A static data member shall not be a direct
       member of an unnamed ([class.pre]) or local ([class.local]) class or
       of a (possibly indirectly) nested class thereof." */
    Optional<Class> around = of;
    while (around && !(around->name() == Name(0) && !around->is_closure())) {
        Optional<Declaration> owner = around->scope().owner();
        around = none_value;
        if (owner)
            around = owner->as_class();
    }
    if (around)
        return context.ill_formed(at, "class.static.data",
                                  "static data member '{}' not allowed in "
                                  "anonymous {}",
                                  name, class_key_spelling(around->key()));
    if (!of.local_type())
        return done;
    return context.ill_formed(at, "class.static.data",
                              "static data member '{}' not allowed in local "
                              "{} '{}'",
                              name, key, of.name());
}

/* the automatic variables of other functions than `in` that expressions
   name otherwise than to read a constant ([basic.def.odr]/4.2: not odr-used
   when "x is a variable of non-reference type that is usable in constant
   expressions and has no mutable subobjects, and E is an element of the set
   of potential results of an expression of non-volatile-qualified non-class
   type to which the lvalue-to-rvalue conversion is applied"; [impl.clang]:
   one of a discarded-value expression, /4.3, is) */
struct EnclosingUses {
    Context &context;
    Optional<Function> in;
    /* those odr-used */
    OwnedArray<ExpressionIndex> found;

    void add(Optional<Expression> e, bool read = false)
    {
        if (e)
            expression(*e, read);
    }
    bool is_constant(Expression named, Variable variable) const
    {
        if (variable.is_constexpr())
            return true;
        if (!variable.is_potentially_constant())
            return false;
        auto value = ConstantExpressionRules(context).evaluate(
            new (context) LvalueToRvalue(named),
            ConstantExpressionRules::Report::Nothing);
        return value && *value;
    }
    void name(Expression e, bool read)
    {
        auto variable = e.named().as_variable();
        if (!variable || !is_automatic(*variable) ||
            variable->scope().function() == in)
            return;
        /* (each instantiation's own answer, and what naming it reported) */
        if (variable->type().is_dependent() ||
            variable->constant_state() == ConstantState::Dependent ||
            (!variable->is_potentially_constant() &&
             !variable->type().is_const()))
            return;
        if (!read || !is_constant(e, *variable))
            found.append(e.index());
    }
    void expression(Expression e, bool read)
    {
        /* /2: the potential results: of a member access, its object; of a
           subscript, the array; of a comma, the second operand; of a
           conditional, the last two */
        uint32_t none = 0;
        switch (e.kind()) {
        case ExpressionKind::Name:
            name(e, read);
            return;
        case ExpressionKind::StatementExpression:
            (*this)(e.body());
            return;
        /* (a class's is its copy constructor's call) */
        case ExpressionKind::LvalueToRvalue:
            read = !e.type().as_class() && !e.operand().type().is_volatile();
            break;
        case ExpressionKind::Indirection:
            read = read && e.is_array_element();
            break;
        case ExpressionKind::Member:
        case ExpressionKind::MemberPointerAccess:
        case ExpressionKind::Binary:
            break;
        case ExpressionKind::Comma:
        case ExpressionKind::Conditional:
            none = 1;
            break;
        case ExpressionKind::Conversion:
            read = read && e.operand().type().as_array();
            break;
        default:
            read = false;
            break;
        }
        for (Expression operand : e.operands()) {
            add(operand, read && !none);
            if (none)
                none--;
        }
    }
    void operator()(Statement s)
    {
        switch (s.kind()) {
        case StatementKind::Declaration:
            for (Variable v : s.variables())
                add(v.initializer());
            break;
        case StatementKind::Assembly:
            for (AssemblyPart part : s.assembly().parts())
                add(part.operand);
            break;
        default:
            break;
        }
        each_in_header(s, *this);
        each_substatement(s, *this);
    }
};

Checked LocalClassRules::definition(Function f, Statement body)
{
    auto of = f.member_of();
    if (!of || !of->local_type() || of->is_closure())
        return done;
    EnclosingUses uses{.context = context, .in = f, .found = {}};
    for (MemberInitializer initializer : f.initializers())
        uses.add(initializer.initializer);
    uses(body);
    Checked result = done;
    for (ExpressionIndex at : uses.found) {
        Expression used = context.expression(at);
        result = odr_used(used.where(), *used.named().as_variable());
    }
    return result;
}

void LocalClassRules::initializer(Expression e, Type type)
{
    EnclosingUses uses{.context = context, .in = none_value, .found = {}};
    /* (a default argument is converted where it is used) */
    uses.add(e, context.within.in_default_argument && !type.as_reference());
    for (ExpressionIndex at : uses.found) {
        Expression used = context.expression(at);
        (void)odr_used(used.where(), *used.named().as_variable());
    }
}

} // namespace cplusplus::sema2
