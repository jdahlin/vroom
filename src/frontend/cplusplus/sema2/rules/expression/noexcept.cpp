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
    bool side_effects = false;
    /* a function called, or a statement expression run */
    bool calls = false;
    void add(OperandEffects inner)
    {
        throwing = throwing || inner.throwing;
        side_effects = side_effects || inner.side_effects;
        calls = calls || inner.calls;
    }
};
static OperandEffects effects(Expression e);

bool ExpressionRules::potentially_throwing(Expression e)
{
    return effects(e).throwing;
}

static bool subobject_construction_throws(Class c, Optional<Class> but);
bool ExpressionRules::may_have_side_effects(Expression e)
{
    OperandEffects found = effects(e);
    return found.side_effects || found.calls;
}

/* [except.spec]/7: the implicit default constructor of `c` is
   potentially-throwing when a subobject's default construction or a
   default member initializer is */
static bool default_construction_throws(Class c)
{
    auto declared = c.default_constructor();
    /* (/11: a defaulted one without a noexcept-specifier as the implicit) */
    if (declared && !(declared->is_defaulted() &&
                      !declared->parameters().noexcept_written()))
        return !declared->parameters().non_throwing();
    return subobject_construction_throws(c, none_value);
}

/* (/8: an inherited constructor's: of those but the base class `but`, and
   that one's constructor) */
static bool constructor_throws(Function f)
{
    auto from = f.inherited_from();
    if (!from)
        return !f.parameters().non_throwing();
    return constructor_throws(*from) ||
           subobject_construction_throws(*f.object_class(),
                                         from->object_class());
}

static bool subobject_construction_throws(Class c, Optional<Class> but)
{
    uint32_t throwing = 0;
    for (BaseClass base : c.bases())
        if (!but || Declaration(*but) != Declaration(base.base))
            throwing +=
                static_cast<uint32_t>(default_construction_throws(base.base));
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (auto initializer = member->default_initializer()) {
            throwing += static_cast<uint32_t>(effects(*initializer).throwing);
            continue;
        }
        Type type = member->type();
        while (auto array = type.as_array())
            type = array->element();
        if (auto inner = type.as_class())
            throwing +=
                static_cast<uint32_t>(default_construction_throws(*inner));
    }
    return throwing != 0;
}

/* of a statement expression's statements, those of its expressions (its
   variables' destructors do not throw, [except.spec]/8, nor their implicit
   constructors: a variable without an initializer) */
struct StatementEffects {
    OperandEffects found;
    void add(Optional<Expression> e)
    {
        if (e)
            found.add(effects(*e));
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

static OperandEffects effects(Expression e)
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
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
        return found;
    /* (clang's: the probed operand's, though it is not run) */
    case ExpressionKind::Constant:
    case ExpressionKind::ConstantProbe:
        return effects(e.operand());
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::Construct:
        found.throwing = constructor_throws(e.called());
        found.calls = true;
        if (e.kind() == ExpressionKind::MemberCall)
            found.add(effects(e.object_pointer()));
        for (Expression argument : e.arguments())
            found.add(effects(argument));
        return found;
    case ExpressionKind::LabelAddress:
        return found;
    case ExpressionKind::StatementExpression: {
        StatementEffects statements;
        statements(e.body());
        statements.found.calls = true;
        return statements.found;
    }
    /* [dcl.init]/8.2: the implicit default constructor's */
    case ExpressionKind::ValueInitialize:
        if (auto c = e.type().as_class())
            found.throwing = default_construction_throws(*c);
        found.calls = true;
        return found;
    /* [dcl.init.aggr]: its elements' */
    case ExpressionKind::Aggregate:
    case ExpressionKind::BracedList:
        for (Expression element : e.arguments())
            found.add(effects(element));
        return found;
    /* [except.spec]/13: a call through a pointer to a function whose type
       is not non-throwing is potentially-throwing */
    case ExpressionKind::IndirectCall:
        found = effects(e.callee());
        found.throwing = !e.callee_type().is_noexcept();
        found.calls = true;
        for (Expression argument : e.arguments())
            found.add(effects(argument));
        return found;
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Conversion:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Unary:
    case ExpressionKind::Materialize:
    case ExpressionKind::Designated:
    case ExpressionKind::BitCast:
        return effects(e.operand());
    case ExpressionKind::Member:
        return effects(e.object());
    case ExpressionKind::Binary:
    case ExpressionKind::Logical:
    case ExpressionKind::Comma:
        found = effects(e.left());
        found.add(effects(e.right()));
        return found;
    case ExpressionKind::Conditional:
        found = effects(e.condition());
        found.add(effects(e.if_true()));
        found.add(effects(e.if_false()));
        return found;
    case ExpressionKind::PostIncrement:
        found = effects(e.operand());
        found.side_effects = true;
        return found;
    case ExpressionKind::Assignment:
        found.side_effects = true;
        found.add(effects(e.assigned_object()));
        found.add(effects(e.assigned_operand()));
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
    OperandEffects found = effects(*operand);
    if (found.side_effects)
        context.warning(operand->where(), "unevaluated-expression",
                        "expression with side effects has no effect in an "
                        "{} context",
                        "unevaluated");
    return new (context)
        NoexceptResult(written, Type::fundamental(FundamentalType::Bool),
                       *operand, !found.throwing);
}

} // namespace cplusplus::sema2
