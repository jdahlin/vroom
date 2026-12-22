/*
 * noexcept.cpp: [expr.unary.noexcept]
 *
 *     noexcept-expression:
 *         noexcept ( expression )
 *
 * and [except.spec]/6, which expressions are potentially-throwing.
 */
#include "../../context/restore.h"
#include "expressions.h"
#include "../template/templates.h"
#include "../../context/expression-nodes.h"

namespace cplusplus::sema2
{

/* what the noexcept operator asks of its operand, found in one walk:
   [except.spec]/6, "An expression E is potentially-throwing if ... E is a
   function call ([expr.call]) whose postfix-expression has a function
   type, or a pointer-to-function type, with a potentially-throwing
   exception specification, or ... any of the immediate subexpressions
   ([intro.execution]) of E is potentially-throwing" (the model has no
   throw-expression, dynamic_cast, typeid or implicit call: no class has a
   user-provided special member, no conversion calls a function); and
   [impl.clang] an effect it surely has, an assignment (a call's are only
   possible ones) */
struct OperandEffects {
    bool throwing = false;
    /* [class.mem]/6: a function it calls whose exception specification is
       not analysed yet */
    Optional<Function> unknown;
    bool side_effects = false;
    /* a function called, or a statement expression run */
    bool calls = false;
    void add(OperandEffects inner)
    {
        throwing = throwing || inner.throwing;
        side_effects = side_effects || inner.side_effects;
        if (!unknown)
            unknown = inner.unknown;
        calls = calls || inner.calls;
    }
};
static OperandEffects effects(Context &context, Expression e);
static OperandEffects subobject_construction(Context &context, Class c,
                                             Optional<Class> but);

Analysed<bool> ExpressionRules::potentially_throwing(Expression e)
{
    OperandEffects found = effects(context, e);
    if (found.unknown)
        return exception_unknown(e.where(), *found.unknown);
    return found.throwing;
}

/* what a call of `f` does ([except.spec]/13.1: its exception specification
   is needed); GNU's nothrow says the same of a call: clang's answer */
static OperandEffects call_effects(Context &context, Function f)
{
    OperandEffects found;
    /* (a failure is in the state) */
    (void)TemplateRules(context).exception_needed(f);
    if (f.parameters().exception_state() == ExceptionState::Known)
        found.throwing =
            !f.parameters().non_throwing() && !f.symbol_attributes().nothrow;
    else
        found.unknown = f;
    return found;
}

bool ExpressionRules::may_have_side_effects(Context &context, Expression e)
{
    OperandEffects found = effects(context, e);
    return found.side_effects || found.calls;
}

/* [except.spec]/7: the implicit default constructor of `c` is
   potentially-throwing when a subobject's default construction or a
   default member initializer is */
static OperandEffects default_construction(Context &context, Class c)
{
    auto declared = c.default_constructor();
    /* (/11: a defaulted one without a noexcept-specifier as the implicit) */
    if (declared && !(declared->is_defaulted() &&
                      !declared->parameters().noexcept_written()))
        return call_effects(context, *declared);
    return subobject_construction(context, c, none_value);
}

/* (/8: an inherited constructor's: of those but the base class `but`, and
   that one's constructor) */
static OperandEffects construction_effects(Context &context, Function f)
{
    auto from = f.inherited_from();
    if (!from)
        return call_effects(context, f);
    OperandEffects found = construction_effects(context, *from);
    found.add(subobject_construction(context, *f.object_class(),
                                     from->object_class()));
    return found;
}

static OperandEffects subobject_construction(Context &context, Class c,
                                             Optional<Class> but)
{
    OperandEffects found;
    for (BaseClass base : c.bases())
        if (!but || Declaration(*but) != Declaration(base.base))
            found.add(default_construction(context, base.base));
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        /* (an ill-formed one is reported: [except.spec]/8 needs it) */
        (void)TemplateRules(context).member_initializer(*member);
        if (auto initializer = member->default_initializer()) {
            found.add(effects(context, *initializer));
            continue;
        }
        Type type = member->type();
        while (auto array = type.as_array())
            type = array->element();
        if (auto inner = type.as_class())
            found.add(default_construction(context, *inner));
    }
    found.side_effects = false;
    return found;
}

/* of a statement expression's statements, those of its expressions (its
   variables' destructors do not throw, [except.spec]/8, nor their implicit
   constructors: a variable without an initializer) */
struct StatementEffects {
    Context &context;
    OperandEffects found;
    void add(Optional<Expression> e)
    {
        if (e)
            found.add(effects(context, *e));
    }
    void operator()(Statement s)
    {
        switch (s.kind()) {
        case StatementKind::Return:
        case StatementKind::Expression:
        case StatementKind::ComputedGoto:
            add(s.operand());
            break;
        case StatementKind::Declaration:
            for (Variable v : s.variables())
                add(v.initializer());
            break;
        case StatementKind::If:
            add(s.condition());
            if (auto init = s.init_statement())
                (*this)(*init);
            break;
        case StatementKind::While:
        case StatementKind::Do:
        case StatementKind::For:
        case StatementKind::Switch:
            add(s.loop_condition());
            add(s.increment());
            if (auto init = s.init_statement())
                (*this)(*init);
            if (auto declared = s.condition_declaration())
                (*this)(*declared);
            break;
        case StatementKind::Assembly:
            for (AssemblyPart part : s.assembly().parts())
                add(part.operand);
            break;
        default:
            break;
        }
        each_substatement(s, *this);
    }
};

static OperandEffects effects(Context &context, Expression e)
{
    OperandEffects found;
    switch (e.kind()) {
    /* (a noexcept-expression's own operand is unevaluated: a leaf) */
    case ExpressionKind::Literal:
    case ExpressionKind::StringLiteral:
    case ExpressionKind::Name:
    case ExpressionKind::This:
    case ExpressionKind::Assigned:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::Noexcept:
    case ExpressionKind::Enumerator:
    case ExpressionKind::MemberAddress:
    case ExpressionKind::SizeOf:
    case ExpressionKind::OffsetOf:
    /* (a dependent operand is decided at instantiation: the
       noexcept-expression is value-dependent then) */
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::OverloadSet:
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
        return found;
    /* (clang's: the probed operand's, though it is not run) */
    case ExpressionKind::Constant:
    case ExpressionKind::ConstantProbe:
        return effects(context, e.operand());
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::Construct:
        found = construction_effects(context, e.called());
        found.calls = true;
        if (e.kind() == ExpressionKind::MemberCall)
            found.add(effects(context, e.object_pointer()));
        for (Expression argument : e.arguments())
            found.add(effects(context, argument));
        return found;
    case ExpressionKind::LabelAddress:
        return found;
    case ExpressionKind::StatementExpression: {
        StatementEffects statements{.context = context, .found = {}};
        statements(e.body());
        statements.found.calls = true;
        return statements.found;
    }
    /* [dcl.init]/8.2: the implicit default constructor's */
    case ExpressionKind::ValueInitialize:
        if (auto c = e.type().as_class())
            found = default_construction(context, *c);
        found.calls = true;
        return found;
    /* [dcl.init.aggr]: its elements' */
    case ExpressionKind::Aggregate:
    case ExpressionKind::BracedList:
        for (Expression element : e.arguments())
            found.add(effects(context, element));
        return found;
    /* [except.spec]/13: a call through a pointer to a function whose type
       is not non-throwing is potentially-throwing */
    case ExpressionKind::IndirectCall:
        found = effects(context, e.callee());
        found.throwing = !e.callee_type().is_noexcept();
        found.calls = true;
        for (Expression argument : e.arguments())
            found.add(effects(context, argument));
        return found;
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Conversion:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Unary:
    case ExpressionKind::Materialize:
    case ExpressionKind::Designated:
    case ExpressionKind::BitCast:
        return effects(context, e.operand());
    case ExpressionKind::Member:
        return effects(context, e.object());
    case ExpressionKind::Binary:
    case ExpressionKind::Logical:
    case ExpressionKind::Comma:
    case ExpressionKind::MemberPointerAccess:
        found = effects(context, e.left());
        found.add(effects(context, e.right()));
        return found;
    case ExpressionKind::Conditional:
        found = effects(context, e.condition());
        found.add(effects(context, e.if_true()));
        found.add(effects(context, e.if_false()));
        return found;
    case ExpressionKind::PostIncrement:
        found = effects(context, e.operand());
        found.side_effects = true;
        return found;
    case ExpressionKind::Assignment:
        found.side_effects = true;
        found.add(effects(context, e.assigned_object()));
        found.add(effects(context, e.assigned_operand()));
        return found;
    }
    return found;
}

/* [expr.unary.noexcept]/1: "The noexcept operator determines whether the
   evaluation of its operand, which is an unevaluated operand
   ([expr.prop]), can throw an exception ([except.throw])."  /2: "The
   result of the noexcept operator is a prvalue of type bool."  /3: "The
   result of the noexcept operator is true unless the expression is
   potentially-throwing ([except.spec])." */
Analysed<Expression>
ExpressionRules::noexcept_expression(NoexceptExpression written)
{
    Restore<uint32_t> operand_of(context.unevaluated, context.unevaluated + 1);
    SyntaxElement written_operand = syntax::noexcept_operand(written);
    if (!written_operand)
        return context.not_yet(written, "expr.unary.noexcept",
                               "this noexcept-expression");
    auto operand = expression(written_operand);
    if (!operand)
        return operand.failure();
    /* [impl.clang] -Wunevaluated-expression: an effect the unevaluated
       operand does not have */
    if (effects(context, *operand).side_effects)
        context.warning(operand->where(), "unevaluated-expression",
                        "expression with side effects has no effect in an "
                        "{} context",
                        "unevaluated");
    return noexcept_of(context.location(written), *operand);
}

Analysed<Expression> ExpressionRules::noexcept_of(Location at,
                                                  Expression operand)
{
    OperandEffects found = effects(context, operand);
    if (found.unknown && !operand.is_type_dependent() &&
        found.unknown->parameters().exception_state() !=
            ExceptionState::Dependent)
        return exception_unknown(at, *found.unknown);
    return new (context) NoexceptResult(
        at, Type::fundamental(FundamentalType::Bool), operand, !found.throwing);
}

/* clang's messages of an exception specification needed before it is
   known */
Failed ExpressionRules::exception_unknown(Location at, Function needed)
{
    switch (needed.parameters().exception_state()) {
    case ExceptionState::Unparsed:
        return context.ill_formed(at, "class.mem",
                                  "exception specification is not available "
                                  "until end of class definition");
    case ExceptionState::Finding:
        return context.ill_formed(at, "except.spec",
                                  "exception specification of '{}' uses itself",
                                  needed.name());
    case ExceptionState::Diagnosed:
        return Failed{Failure::Diagnosed};
    case ExceptionState::Unsupported:
        return Failed{Failure::Unsupported};
    case ExceptionState::Dependent:
    case ExceptionState::Uninstantiated:
    case ExceptionState::Known:
        break;
    }
    return context.not_yet(at, "except.spec",
                           "this function's exception specification here");
}

} // namespace cplusplus::sema2
