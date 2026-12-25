/*
 * defaulted-comparison.cpp: [class.compare] Comparisons.  A defaulted
 * comparison operator function is defined as soon as its class is
 * complete, so that overload resolution knows a deleted one and the type
 * of one returning auto: the body [class.eq]/3, [class.spaceship]/3 or
 * [class.compare.secondary]/2 describes, made of the comparisons an
 * expression would make.
 */
#include "defaulted-comparison.h"
#include "../../context/expression-nodes.h"
#include "../../context/statement-nodes.h"
#include "../declaration/declarations.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../overload/overload-resolution.h"
#include "../template/templates.h"
#include "special-members.h"

namespace cplusplus::sema2
{

namespace
{

BinaryOperator operator_named(Name name)
{
    switch (name.operator_token()) {
    case PreprocessingOpOrPunc::EqualEqual:
        return BinaryOperator::Equal;
    case PreprocessingOpOrPunc::ExclamationEqual:
        return BinaryOperator::NotEqual;
    case PreprocessingOpOrPunc::Less:
        return BinaryOperator::Less;
    case PreprocessingOpOrPunc::LessEqual:
        return BinaryOperator::LessEqual;
    case PreprocessingOpOrPunc::Greater:
        return BinaryOperator::Greater;
    case PreprocessingOpOrPunc::GreaterEqual:
        return BinaryOperator::GreaterEqual;
    default:
        return BinaryOperator::ThreeWay;
    }
}

/* [class.compare.default]/4: no function a comparison calls is
   non-constexpr; with `Called::Comparisons`, but for the conversions of its
   operands */
enum class Called : uint8_t { All, Comparisons };

/* ([impl.clang]: nor is a category's comparison with 0, which only the
   definition [class.spaceship]/3 gives has) */
bool is_operand_function(Function f)
{
    return f.name() == Name::conversion_function() ||
           f.name() ==
               Name::operator_of(PreprocessingOpOrPunc::ExclamationEqual);
}

bool calls_constexpr(Expression e, Called which)
{
    switch (e.kind()) {
    case ExpressionKind::MemberCall:
    case ExpressionKind::Call: {
        if (e.called().constexpr_kind() == ConstexprKind::None &&
            (which == Called::All || !is_operand_function(e.called())))
            return false;
        bool all = e.kind() != ExpressionKind::MemberCall ||
                   calls_constexpr(e.object_pointer(), which);
        for (Expression argument : e.arguments())
            all = all && calls_constexpr(argument, which);
        return all;
    }
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Conversion:
    case ExpressionKind::Unary:
    case ExpressionKind::Materialize:
    case ExpressionKind::BitCast:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
        return calls_constexpr(e.operand(), which);
    case ExpressionKind::Binary:
    case ExpressionKind::Logical:
        return calls_constexpr(e.left(), which) &&
               calls_constexpr(e.right(), which);
    case ExpressionKind::Conditional:
        return calls_constexpr(e.condition(), which) &&
               calls_constexpr(e.if_true(), which) &&
               calls_constexpr(e.if_false(), which);
    default:
        return true;
    }
}

/* what a definition's statements call, for the implicit constexpr
   ([class.compare.default]/4) and exception specification
   ([except.spec]/7) */
struct Calls {
    Context &context;
    Checked known = done;
    bool constexpr_ = true;
    bool compares_constexpr = true;
    bool throwing = false;
    void add(Expression e)
    {
        constexpr_ = constexpr_ && calls_constexpr(e, Called::All);
        compares_constexpr =
            compares_constexpr && calls_constexpr(e, Called::Comparisons);
        auto throws = ExpressionRules(context).potentially_throwing(e);
        if (!throws)
            known = throws.failure();
        throwing = throwing || !throws || *throws;
    }
    void add(Statement s)
    {
        switch (s.kind()) {
        case StatementKind::Compound:
            for (Statement inner : s.statements())
                add(inner);
            return;
        case StatementKind::Declaration:
            for (Variable v : s.variables())
                add(*v.initializer());
            return;
        case StatementKind::If:
            add(s.condition());
            return;
        case StatementKind::For:
            add(*s.loop_condition());
            add(s.body());
            return;
        case StatementKind::Return:
            add(*s.operand());
            return;
        default:
            return;
        }
    }
};

/* [class.spaceship]/1: a <=> declared for the class or a base: "overload
   resolution for a <=> b ... finds at least one viable candidate" */
bool declares_three_way(Context &context, Class c)
{
    Name name = Name::operator_of(PreprocessingOpOrPunc::Spaceship);
    if (c.members().find(name))
        return true;
    for (Optional<FriendIndex> f = c.first_friend(); f;)
        if (context.next_friend(f).name() == name)
            return true;
    for (BaseClass base : c.bases())
        if (declares_three_way(context, base.base))
            return true;
    return false;
}

} // namespace

const char *ComparisonRules::kind_of(Name name)
{
    switch (operator_named(name)) {
    case BinaryOperator::Equal:
    case BinaryOperator::NotEqual:
        return "equality comparison operator";
    case BinaryOperator::ThreeWay:
        return "three-way comparison operator";
    default:
        return "relational comparison operator";
    }
}

bool ComparisonRules::is_comparison(Name name)
{
    if (!name.is_operator())
        return false;
    switch (name.operator_token()) {
    case PreprocessingOpOrPunc::EqualEqual:
    case PreprocessingOpOrPunc::ExclamationEqual:
    case PreprocessingOpOrPunc::Spaceship:
    case PreprocessingOpOrPunc::Less:
    case PreprocessingOpOrPunc::LessEqual:
    case PreprocessingOpOrPunc::Greater:
    case PreprocessingOpOrPunc::GreaterEqual:
        return true;
    default:
        return false;
    }
}

/* [class.compare.default]/1: "a non-static const non-volatile member of C
   having one parameter of type const C& ..., or a friend of C having
   either two parameters of type const C& or two parameters of type C"
   (clang's words) */
Checked ComparisonRules::declared(Function function, Class of,
                                  bool first_declaration)
{
    Location where = defined_at.value_or(function.where());
    const char *kind = kind_of(function.name());
    ParameterList parameters = function.parameters();
    bool member = static_cast<bool>(function.member_of());
    Type object = Type::of_class(of);
    Type reference = context.reference_to(
        context.qualified(object, CvQualifiers{.const_ = true}), true);
    if (member && !function.object_class())
        return context.not_yet(where, "class.compare.default",
                               "a static comparison operator function");
    FunctionParameters given = function.declared_parameters();
    if (member && given.object_ref == RefQualifier::Rvalue)
        return context.ill_formed(where, "class.compare.default",
                                  "ref-qualifier '&&' is not allowed on a "
                                  "defaulted comparison operator");
    if (member && given.object_cv.volatile_)
        return context.ill_formed(where, "class.compare.default",
                                  "defaulted comparison function must not be "
                                  "volatile");
    if (member && !given.object_cv.const_)
        return context.ill_formed(where, "class.compare.default",
                                  "defaulted member {} must be "
                                  "const-qualified",
                                  kind);
    Optional<Type> first;
    for (Parameter parameter : parameters) {
        Type type = parameter.type.unqualified();
        bool fits = type == reference || (!member && type == object);
        /* (a specialization may make it the class's: each is judged) */
        if (!fits && type.is_dependent())
            continue;
        if (!fits)
            return context.ill_formed(
                where, "class.compare.default",
                "invalid parameter type for defaulted {}; found '{}', "
                "expected '{}'",
                kind, parameter.type, reference);
        if (first && !(*first == type))
            return context.ill_formed(
                where, "class.compare.default",
                "parameters for defaulted {} must have the same type (found "
                "'{}' vs '{}')",
                kind, *first, type);
        first = type;
    }
    /* [class.eq]/1, [class.compare.secondary]/1: "shall have a declared
       return type bool" */
    Type returns = function.return_type();
    bool three_way =
        operator_named(function.name()) == BinaryOperator::ThreeWay;
    if (!three_way && !returns.is_dependent() &&
        !(returns == Type::fundamental(FundamentalType::Bool)))
        return context.ill_formed(where, "class.eq",
                                  "return type for defaulted {} must be "
                                  "'bool', not '{}'",
                                  kind, returns);
    /* [class.spaceship]/2: "If R is auto", no other placeholder */
    if (three_way && returns.has_placeholder() &&
        !(returns == Type::placeholder()))
        return context.ill_formed(where, "class.spaceship",
                                  "deduced return type for defaulted {} must "
                                  "be 'auto', not '{}'",
                                  kind, returns);
    function.mark_defaulted_comparison(context, first_declaration);
    return done;
}

Checked ComparisonRules::declare_equality(Class of)
{
    Name equality = Name::operator_of(PreprocessingOpOrPunc::EqualEqual);
    Name three_way = Name::operator_of(PreprocessingOpOrPunc::Spaceship);
    /* /5: "If the member-specification does not explicitly declare any
       member or friend named operator==" */
    if (of.members().find(equality))
        return done;
    ScratchFrame<Function> defaulted(context.scratch);
    for (Optional<FriendIndex> f = of.first_friend(); f;) {
        Declaration d = context.next_friend(f);
        if (d.name() == equality)
            return done;
        auto function = d.as_function();
        if (function && d.name() == three_way && function->is_defaulted())
            defaulted.append(*function);
    }
    for (Declaration d : of.members()) {
        auto function = d.as_function();
        if (function && d.name() == three_way && function->is_defaulted())
            defaulted.append(*function);
    }
    /* "with the same access and function-definition and in the same class
       scope as the respective three-way comparison operator function,
       except that the return type is replaced with bool and the
       declarator-id is replaced with operator==" */
    Type bool_ = Type::fundamental(FundamentalType::Bool);
    /* (each function's errors are its own) */
    Failures failed;
    for (Function from : defaulted) {
        FunctionParameters given = from.declared_parameters();
        FunctionParameters parameters = context.parameters_start();
        parameters.non_throwing = given.noexcept_written && given.non_throwing;
        parameters.noexcept_written = given.noexcept_written;
        parameters.object_cv = given.object_cv;
        parameters.object_ref = given.object_ref;
        for (Parameter parameter : from.parameters())
            context.add_parameter(parameters, parameter);
        if (from.member_of()) {
            Function made = context.declare_function(
                from.where(), equality, bool_, parameters, false,
                from.constexpr_kind(), false);
            context.member_accessed(made, from.member_access(),
                                    from.access_written());
            made.mark_defaulted_comparison(context, true);
            failed.add(implicit_virtual(made, from, of));
            continue;
        }
        Optional<Function> before;
        for (Declaration d : from.scope())
            if (auto function = d.as_function();
                function && d.name() == equality &&
                BetterFunction::same_parameters(*function, from))
                before = function;
        if (before) {
            context.befriend(of, *before);
            Function again = *before;
            again.mark_defaulted_comparison(context, false);
            again.mark_defaulted_later(context);
            context.comparisons_declared_before.append(
                {.comparison = before->index(),
                 .at = from.where(),
                 .implicit = true});
            continue;
        }
        Function made = context.declare_hidden_function(
            from.scope(), from.where(), equality, bool_, parameters,
            from.constexpr_kind());
        context.befriend(of, made);
        made.mark_defaulted_comparison(context, true);
    }
    if (failed)
        return failed.failed();
    return done;
}

/* /5: "declared with friend, virtual, constexpr, or consteval if the
   three-way comparison operator function is so declared" (note 2): `made` is
   virtual when `from` says so or it overrides a function itself, and
   `override` is of it too (clang's words) */
Checked ComparisonRules::implicit_virtual(Function made, Function from,
                                          Class of)
{
    bool overrides = DeclarationRules::overrides_any(made, of);
    if (!overrides && from.is_override_written() && !from.is_virtual_written())
        return context.ill_formed(from.where(), "class.virtual",
                                  "only virtual member functions can be "
                                  "marked 'override'");
    if (!overrides && from.is_override_written())
        return context.ill_formed(from.where(), "class.virtual",
                                  "'{}' marked 'override' but does not "
                                  "override any member functions",
                                  made.name());
    if (!overrides && !from.is_virtual_written())
        return done;
    return DeclarationRules::instantiated_virtual_function(context, made, of,
                                                           from);
}

/* /1: "A definition of a comparison operator as defaulted that appears in a
   class shall be the first declaration of that function"; [dcl.fct.def.default]
   /5: nor may one declared before be defined as deleted (clang's words) */
Checked ComparisonRules::declared_before(Function function)
{
    Location where = function.where();
    const char *implicit = "";
    for (const Context::ComparisonDeclaredBefore &one :
         context.comparisons_declared_before)
        if (one.comparison == function.index()) {
            where = one.at;
            implicit = "";
            if (one.implicit)
                implicit = "the corresponding implicit 'operator==' for ";
        }
    Failed failed = Failed{Failure::Diagnosed};
    if (function.is_deleted())
        failed = context.ill_formed(where, "dcl.fct.def.default",
                                    "defaulting {}this {} would delete it "
                                    "after its first declaration",
                                    implicit, kind_of(function.name()));
    else
        failed = context.ill_formed(where, "class.compare.default",
                                    "defaulting this {} is not allowed "
                                    "because it was already declared outside "
                                    "the class",
                                    kind_of(function.name()));
    context.note(function.where(), "previous declaration is here");
    return failed;
}

/* [dcl.fct.def.default]/5: "defined at the point where it is explicitly
   defaulted; if such a function is implicitly defined as deleted, the
   program is ill-formed" */
Checked ComparisonRules::define_after_declaration(Function function, Class of,
                                                  Function definition)
{
    for (const Context::ComparisonDeclaredBefore &one :
         context.comparisons_declared_before)
        if (one.comparison == definition.index())
            defined_at = one.at;
    if (Checked made = declared(function, of, false); !made)
        return made;
    function.mark_defaulted_later(context);
    /* (a member of a class template: each specialization's) */
    if (of.members().is_templated())
        return done;
    if (Checked made = define(function, of); !made)
        return made;
    if (function.is_deleted())
        return context.ill_formed(at, "dcl.fct.def.default",
                                  "defaulting this {} would delete it after "
                                  "its first declaration",
                                  kind_of(function.name()));
    /* [dcl.fct.def.default]/5: "defined at the point where it is explicitly
       defaulted", used in this unit or not */
    TemplateRules(context).use_compared(function, at);
    return done;
}

/* a definition found ill-formed when its class was complete, needed now:
   its errors ([impl.clang]: one that nothing uses has none) */
void ComparisonRules::needed(Context &context, Function function, Location by)
{
    if (!function.is_ill_formed_comparison() || context.is_trapping())
        return;
    Optional<Class> of = function.object_class();
    for (Parameter parameter : function.parameters())
        if (!of)
            of = parameter.type.without_reference().as_class();
    if (!of)
        return;
    function.mark_ill_formed_comparison(context, false);
    function.mark_comparison_reported(context);
    ComparisonRules rules(context, *of);
    rules.errors_now = true;
    EnteredScope in_class(context, of->members());
    if (Checked made = rules.define(function, *of); !made)
        context.note(by, "in defaulted {} for '{}' first required here",
                     kind_of(function.name()), *of);
}

Checked ComparisonRules::define(Class of)
{
    if (of.members().is_templated())
        return done;
    ScratchFrame<Function> comparisons(context.scratch);
    for (Declaration d : of.members())
        if (auto function = d.as_function();
            function && function->is_defaulted() && is_comparison(d.name()))
            comparisons.append(*function);
    for (Optional<FriendIndex> f = of.first_friend(); f;) {
        Declaration d = context.next_friend(f);
        if (auto function = d.as_function();
            function && function->is_defaulted() && is_comparison(d.name()) &&
            !function->body() && !function->is_deleted())
            comparisons.append(*function);
    }
    /* (the secondary ones after those they call; each one's errors are its
       own) */
    Failures failed;
    for (bool secondary : {false, true})
        for (Function function : comparisons) {
            BinaryOperator op = operator_named(function.name());
            bool primary =
                op == BinaryOperator::Equal || op == BinaryOperator::ThreeWay;
            if (primary == secondary)
                continue;
            if (Checked defined = define(function, of); !defined) {
                failed.add(defined);
                continue;
            }
            if (function.is_defaulted_later() && !function.object_class())
                failed.add(declared_before(function));
        }
    if (failed)
        return failed.failed();
    return done;
}

Checked ComparisonRules::define(Function function, Class of)
{
    at = defined_at.value_or(function.where());
    /* the parameters, named: the definition's body names them */
    FunctionParameters given = function.declared_parameters();
    FunctionParameters named = context.parameters_start();
    named.object_cv = given.object_cv;
    named.non_throwing = given.non_throwing;
    named.noexcept_written = given.noexcept_written;
    std::array<const char *, 2> names{"x", "y"};
    uint32_t i = 0;
    for (Parameter parameter : function.parameters())
        context.add_parameter(named, {.type = parameter.type,
                                      .where = at,
                                      .name = context.name_of(names[i++ & 1])});
    FunctionScope scope(context, function.return_type(),
                        context.parameter_list(named), function);
    Restore<Optional<DeclarationIndex>> calls_of(context.comparing,
                                                 function.index());
    Scope parameter_scope = context.scope();
    ScratchFrame<Statement> statements(context.scratch);
    Compared so_far;
    {
        BlockScope body(context);
        if (Checked made = definition(function, of, statements, so_far); !made)
            return made;
    }
    if (so_far.is_ill_formed) {
        function.mark_ill_formed_comparison(context, true);
        return done;
    }
    if (so_far.is_deleted) {
        if (!function.instantiated_from() && !function.is_defaulted_later())
            context.warning(at, "defaulted-function-deleted",
                            "explicitly defaulted {} is implicitly deleted",
                            kind_of(function.name()));
        function.mark_deleted(context);
        return done;
    }
    Statement body = new (context) CompoundNode(at, statements);
    /* [class.compare.default]/4: implicitly constexpr when it is
       constexpr-compatible */
    Calls calls{.context = context};
    calls.add(body);
    if (!calls.known)
        return calls.known;
    /* [impl.clang]: a conversion of an operand that is not constexpr is no
       error (a call of the function is no constant expression) */
    if (!calls.compares_constexpr &&
        function.constexpr_kind() != ConstexprKind::None &&
        !context.has(LanguageFeature::ConstexprWithoutConstantResult))
        return context.ill_formed(
            at, "dcl.fct.def.default",
            "defaulted definition of {} cannot be declared constexpr because "
            "it invokes a non-constexpr comparison function",
            kind_of(function.name()));
    SpecialMemberRules special(context);
    special.prepare_calls(function);
    if (Checked checked = special.parameters_destroyed(function); !checked)
        return checked;
    function.define(context, body, named, parameter_scope);
    function.define_comparison(context, calls.constexpr_, !calls.throwing);
    return done;
}

Checked ComparisonRules::definition(Function function, Class of,
                                    ScratchFrame<Statement> &statements,
                                    Compared &so_far)
{
    std::array<Optional<Expression>, 2> operands;
    uint32_t given = 0;
    if (function.object_class()) {
        auto pointer = ExpressionRules(context).this_expression(at);
        if (!pointer)
            return pointer.failure();
        Expression object = new (context)
            Indirection(at, *pointer, pointer->type().as_pointer()->pointee());
        operands[given++] = object;
    }
    for (Declaration d : *context.scope().enclosing())
        if (auto parameter = d.as_variable(); parameter && given < 2) {
            Expression named = new (context) VariableName(at, *parameter);
            operands[given++] = named;
        }
    if (given != 2)
        return context.not_yet(at, "class.compare.default",
                               "a defaulted comparison of these parameters");
    Expression x = *operands[0];
    Expression y = *operands[1];
    BinaryOperator op = operator_named(function.name());
    if (op != BinaryOperator::Equal && op != BinaryOperator::ThreeWay)
        return compared(function, of, statements, x, y, so_far);
    if (forbids_comparison(of)) {
        so_far.is_deleted = true;
        return done;
    }
    bool deduced = op == BinaryOperator::ThreeWay &&
                   function.return_type().is_placeholder();
    if (op == BinaryOperator::ThreeWay && !deduced) {
        so_far.returns = function.return_type().unqualified();
        if (so_far.returns->as_reference())
            return context.not_yet(at, "class.spaceship",
                                   "a defaulted <=> that returns a reference");
        if (Checked complete =
                TemplateRules(context).complete(function.return_type());
            !complete)
            return complete;
    }
    if (deduced) {
        /* [class.spaceship]/2: "The return type is deduced as the common
           comparison type ... of R0, R1, ..., Rn-1": a pass that only finds
           the types */
        so_far.common = ComparisonCategory::Strong;
        if (Checked types = subobjects(statements, of, x, y, so_far); !types)
            return types;
        if (so_far.is_deleted)
            return done;
        auto returns =
            ComparisonCategoryRules(context).needed(at, *so_far.common);
        if (!returns)
            return returns.failure();
        so_far.common = none_value;
        so_far.returns = Type::of_class(*returns);
        function.deduce_return_type(context, Type::of_class(*returns));
    }
    return compared(function, of, statements, x, y, so_far);
}

/* the statements of the definition.  What is wrong with them, but not with
   overload resolution's answers, is an error where the function is defined:
   when it is used ([class.compare.default]/1), one defaulted after its first
   declaration at once */
Checked ComparisonRules::compared(Function function, Class of,
                                  ScratchFrame<Statement> &statements,
                                  Expression x, Expression y, Compared &so_far)
{
    if (errors_now || function.is_defaulted_later()) {
        Restore<bool> now(errors_now, true);
        return compared_subobjects(function, of, statements, x, y, so_far);
    }
    uint32_t refused = context.refusals();
    Diagnostics::Trap trap(context);
    Checked made = compared_subobjects(function, of, statements, x, y, so_far);
    if (made || context.refusals() != refused ||
        made.failure().why != Failure::Diagnosed)
        return made;
    trap.answered();
    /* (its class's virtual table uses it) */
    if (function.is_virtual())
        return context.not_yet(at, "class.compare.default",
                               "an ill-formed defaulted comparison that is "
                               "virtual");
    so_far.is_ill_formed = true;
    return done;
}

Checked ComparisonRules::compared_subobjects(
    Function function, Class of, ScratchFrame<Statement> &statements,
    Expression x, Expression y, Compared &so_far)
{
    BinaryOperator op = operator_named(function.name());
    if (op != BinaryOperator::Equal && op != BinaryOperator::ThreeWay)
        return secondary(statements, function.name(), x, y, so_far);
    if (Checked compared = subobjects(statements, of, x, y, so_far); !compared)
        return compared;
    if (so_far.is_deleted)
        return done;
    if (op == BinaryOperator::ThreeWay)
        return finish_three_way(statements, *so_far.returns);
    /* [class.eq]/3: "If no such index exists, V is true" */
    Expression all = new (context)
        LiteralExpression(at, Type::fundamental(FundamentalType::Bool), 1,
                          LiteralCategory::Boolean);
    if (so_far.equal)
        all = *so_far.equal;
    statements.append(new (context) ReturnNode(at, all));
    return done;
}

/* [class.compare.default]/2: "deleted if any non-static data member of C is
   of reference type or C has variant members" */
bool ComparisonRules::forbids_comparison(Class of)
{
    bool forbids = false;
    for (Declaration d : of.members())
        if (auto member = d.as_data_member()) {
            auto anonymous = member->anonymous_class();
            forbids = forbids || member->type().as_reference() ||
                      of.key() == ClassKey::Union ||
                      (anonymous && forbids_comparison(*anonymous));
        }
    return forbids;
}

/* [class.compare.default]/3: `x` op `y`, contextually converted to bool
   when `as_bool`; none when it is not usable (what makes it so is not
   reported: the function is deleted) */
Analysed<Optional<Expression>> ComparisonRules::usable(BinaryOperator op,
                                                       Expression x,
                                                       Expression y,
                                                       bool as_bool)
{
    ExpressionRules rules(context);
    uint32_t refused = context.refusals();
    {
        Diagnostics::Trap trap(context);
        uint32_t chosen = context.operators_chosen;
        auto compared = rules.binary_values(at, op, x, y);
        if (compared && !as_bool)
            return Optional<Expression>(*compared);
        if (compared) {
            auto converted = rules.contextually_converted(at, *compared);
            if (converted && *converted)
                return converted;
        }
        if (context.refusals() != refused) {
            if (!compared)
                return compared.failure();
            return context.refused_quietly();
        }
        /* (deleted where overload resolution finds no usable function; what
           is wrong with the call of the one it found, or with its value, is
           wrong with the definition) */
        if (!compared && context.operators_chosen == chosen) {
            trap.answered();
            return Optional<Expression>();
        }
        if (!errors_now)
            return Failed{Failure::Diagnosed};
    }
    auto compared = rules.binary_values(at, op, x, y);
    if (!compared)
        return compared.failure();
    auto converted = rules.contextually_converted(at, *compared);
    if (converted && !*converted)
        return rules.not_contextually_bool(at, *compared);
    return converted;
}

/* [class.compare.default]/6: "The direct base class subobjects of C ...,
   followed by the non-static data members of C" */
Checked ComparisonRules::subobjects(ScratchFrame<Statement> &statements,
                                    Class of, Expression x, Expression y,
                                    Compared &so_far)
{
    ExpressionRules rules(context);
    for (BaseClass base : of.bases()) {
        Expression base_x = new (context) BaseSubobject(x, base.base);
        Expression base_y = new (context) BaseSubobject(y, base.base);
        if (Checked compared = subobject(statements, base_x, base_y, so_far);
            !compared || so_far.is_deleted)
            return compared;
    }
    for (Declaration d : of.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        /* ([class.bit]/2: an unnamed bit-field is no member) */
        if (member->bit_width() && member->name() == Name(0))
            continue;
        Expression member_x = rules.data_member_access(at, x, *member, false);
        Expression member_y = rules.data_member_access(at, y, *member, false);
        /* (an anonymous struct's members are the class's) */
        Checked compared = done;
        if (auto anonymous = member->anonymous_class())
            compared =
                subobjects(statements, *anonymous, member_x, member_y, so_far);
        else
            compared = subobject(statements, member_x, member_y, so_far);
        if (!compared || so_far.is_deleted)
            return compared;
    }
    return done;
}

/* /6: "any subobject of array type is recursively expanded to the sequence
   of its elements, in the order of increasing subscript" (in a loop) */
Checked ComparisonRules::subobject(ScratchFrame<Statement> &statements,
                                   Expression x, Expression y, Compared &so_far)
{
    ExpressionRules rules(context);
    /* [impl.clang]: the implied comparison of complex values is ambiguous,
       so the operator is deleted */
    if (x.type().as_complex()) {
        so_far.is_deleted = true;
        return done;
    }
    if (auto array = x.type().as_array()) {
        if (!array->has_bound())
            return context.not_yet(at, "class.compare.default",
                                   "a defaulted comparison of an array of "
                                   "unknown bound");
        if (so_far.equal)
            statements.append(unless_equal(so_far));
        auto loop = elements(x, y, array->bound(), so_far);
        if (!loop)
            return loop.failure();
        if (*loop)
            statements.append(**loop);
        return done;
    }
    if (so_far.returns || so_far.common) {
        auto step = three_way_step(x, y, so_far);
        if (!step)
            return step.failure();
        if (*step)
            statements.append(**step);
        return done;
    }
    /* [class.eq]/2: deleted "unless ... xi == xi is usable" */
    auto equal = usable(BinaryOperator::Equal, x, y, true);
    if (!equal)
        return equal.failure();
    if (!*equal) {
        so_far.is_deleted = true;
        return done;
    }
    if (!so_far.equal) {
        so_far.equal = **equal;
        return done;
    }
    auto both = rules.logical_values(at, true, *so_far.equal, **equal);
    if (!both)
        return both.failure();
    so_far.equal = *both;
    return done;
}

/* the comparisons joined so far, tested: if (! equal) return false; */
Statement ComparisonRules::unless_equal(Compared &so_far)
{
    Expression false_ = new (context)
        LiteralExpression(at, Type::fundamental(FundamentalType::Bool), 0,
                          LiteralCategory::Boolean);
    Statement return_ = new (context) ReturnNode(at, false_);
    ScratchFrame<Statement> none(context.scratch);
    Statement nothing = new (context) CompoundNode(at, none);
    Expression equal = *so_far.equal;
    so_far.equal = none_value;
    return new (context) IfNode(at, none_value, equal, nothing, return_);
}

/* the elements of the arrays `x` and `y` in a loop,

       for (size_t i = 0; i != bound; ++i)
           compare x[i] and y[i], return if they differ

   none when only their type is asked, or a deleted definition found */
Analysed<Optional<Statement>> ComparisonRules::elements(Expression x,
                                                        Expression y,
                                                        uint64_t bound,
                                                        Compared &so_far)
{
    ExpressionRules rules(context);
    Type size = Type::fundamental(context.size_type());
    BlockScope block(context);
    Variable index =
        context.declare_variable(at, context.name_of("i"), size,
                                 {.duration = StorageDuration::Automatic,
                                  .constexpr_ = false,
                                  .internal = false,
                                  .defined = true});
    Expression zero =
        new (context) LiteralExpression(at, size, 0, LiteralCategory::Integer);
    context.initialize_variable(index, zero);
    Expression named = new (context) VariableName(at, index);
    auto element_x = rules.subscript_values(at, x, named);
    if (!element_x)
        return element_x.failure();
    auto element_y = rules.subscript_values(at, y, named);
    if (!element_y)
        return element_y.failure();
    ScratchFrame<Statement> compared(context.scratch);
    if (Checked made = subobject(compared, *element_x, *element_y, so_far);
        !made)
        return made.failure();
    if (so_far.is_deleted || so_far.common)
        return Optional<Statement>();
    if (so_far.equal)
        compared.append(unless_equal(so_far));
    Expression last = new (context)
        LiteralExpression(at, size, bound, LiteralCategory::Integer);
    auto differ =
        rules.binary_values(at, BinaryOperator::NotEqual, named, last);
    if (!differ)
        return differ.failure();
    auto next = rules.increment_values(at, 0, named);
    if (!next)
        return next.failure();
    Statement body = new (context) CompoundNode(at, compared);
    Statement loop = new (context)
        LoopNode(StatementKind::For, at, none_value, *differ, *next, body);
    ScratchFrame<Variable> variables(context.scratch);
    variables.append(index);
    Statement declaration = new (context) DeclarationNode(at, variables);
    ScratchFrame<Statement> both(context.scratch);
    both.append(declaration);
    both.append(loop);
    return Optional<Statement>(new (context) CompoundNode(at, both));
}

/* [class.spaceship]/2: the return type is deduced of the types of the
   subobjects' comparisons: whether the function that compares `x`,
   which is then reported, has none yet */
bool ComparisonRules::undeduced(Expression x)
{
    auto c = x.type().as_class();
    if (!c)
        return false;
    Optional<Function> by;
    for (Declaration d : c->members())
        if (auto f = d.as_function();
            f && f->has_undeduced_return() &&
            f->name() == Name::operator_of(PreprocessingOpOrPunc::Spaceship))
            by = f;
    if (!by)
        return false;
    DiagnosticText what;
    bool member = x.kind() == ExpressionKind::Member;
    if (member)
        context.format(what, "member '{}'", x.declaration()->name());
    else
        context.format(what, "base class '{}'", x.type().unqualified());
    (void)context.ill_formed(at, "class.spaceship",
                             "return type of defaulted 'operator<=>' cannot be "
                             "deduced because three-way comparison for {} has "
                             "a deduced return type and is not yet defined",
                             what.text());
    if (member)
        context.note(x.declaration()->where(), "{} declared here", what.text());
    context.note(by->where(), "selected 'operator<=>' for {} declared here",
                 what.text());
    return true;
}

/* [class.spaceship]/3, of one subobject:

       R c = xi <=> yi;
       if (c != 0)
           return c;
 */
Analysed<Optional<Statement>>
ComparisonRules::three_way_step(Expression x, Expression y, Compared &so_far)
{
    ExpressionRules rules(context);
    ComparisonCategoryRules categories(context);
    uint32_t refused = context.refusals();
    auto compared = usable(BinaryOperator::ThreeWay, x, y, false);
    if (!compared && so_far.common && context.refusals() == refused)
        return context.not_yet(at, "class.compare.default",
                               "an ill-formed comparison of a subobject whose "
                               "type is deduced");
    if (!compared)
        return compared.failure();
    Optional<Expression> value = *compared;
    if (so_far.common) {
        /* /2: "deleted if that expression is not usable or if Ri is not a
           comparison category type" */
        Optional<ComparisonCategory> category;
        if (value)
            category = categories.of(value->type());
        if (!category && undeduced(x)) {
            so_far.is_deleted = true;
            return Optional<Statement>();
        }
        if (!category)
            so_far.is_deleted = true;
        else if (*category < *so_far.common)
            so_far.common = *category;
        return Optional<Statement>();
    }
    Type returns = *so_far.returns;
    auto c = x.type().as_class();
    if (value) {
        auto as_returned = converted(*value, returns);
        if (!as_returned)
            return as_returned.failure();
        value = *as_returned;
    } else if (!c || !declares_three_way(context, *c)) {
        auto made = synthesized(x, y, returns);
        if (!made)
            return made.failure();
        value = *made;
    }
    if (!value) {
        so_far.is_deleted = true;
        return Optional<Statement>();
    }
    /* (an object of type R, whatever the comparison's value is) */
    if (value->category() != ValueCategory::Prvalue) {
        auto copied =
            InitializationRules(context).copy_initialize(returns, *value);
        if (!copied)
            return copied.failure();
        value = *copied;
    }
    BlockScope block(context);
    Variable variable =
        context.declare_variable(at, context.name_of("c"), returns,
                                 {.duration = StorageDuration::Automatic,
                                  .constexpr_ = false,
                                  .internal = false,
                                  .defined = true});
    context.initialize_variable(variable, *value);
    Expression zero = new (context)
        LiteralExpression(at, Type::fundamental(FundamentalType::Int), 0,
                          LiteralCategory::Integer);
    Expression named = new (context) VariableName(at, variable);
    auto unequal =
        rules.binary_values(at, BinaryOperator::NotEqual, named, zero);
    if (!unequal)
        return unequal.failure();
    auto condition = rules.contextually_converted(at, *unequal);
    if (!condition)
        return condition.failure();
    if (!*condition)
        return rules.not_contextually_bool(at, *unequal);
    auto returned =
        InitializationRules(context).copy_initialize(returns, named);
    if (!returned)
        return returned.failure();
    Statement return_ = new (context) ReturnNode(at, *returned);
    Statement test =
        new (context) IfNode(at, none_value, **condition, return_, none_value);
    ScratchFrame<Variable> variables(context.scratch);
    variables.append(variable);
    Statement declaration = new (context) DeclarationNode(at, variables);
    ScratchFrame<Statement> both(context.scratch);
    both.append(declaration);
    both.append(test);
    return Optional<Statement>(new (context) CompoundNode(at, both));
}

/* static_cast<R>(`value`), R the type `returns`; none when it is not
   valid: of two standard categories, to a stronger one ([cmp.strongord],
   [cmp.weakord]: conversion functions to the weaker) */
Analysed<Optional<Expression>> ComparisonRules::converted(Expression value,
                                                          Type returns)
{
    ComparisonCategoryRules categories(context);
    if (value.type().unqualified() == returns)
        return Optional<Expression>(value);
    auto from = categories.of(value.type());
    auto to = categories.of(returns);
    if (from && to && *to > *from)
        return Optional<Expression>();
    auto cast = ExpressionRules(context).explicit_conversion(
        at, returns, value, WrittenCast::Static);
    if (!cast)
        return cast.failure();
    return Optional<Expression>(*cast);
}

/* [class.spaceship]/1: the synthesized three-way comparison by == and <,
   of a category type R:

       a == b ? R::equivalent : a < b ? R::less : R::greater

   and of partial_ordering b < a ? greater : unordered; none when it is
   not defined */
Analysed<Optional<Expression>>
ComparisonRules::synthesized(Expression x, Expression y, Type type)
{
    ComparisonCategoryRules categories(context);
    auto category = categories.of(type);
    if (!category)
        return Optional<Expression>();
    Class returns = *type.as_class();
    auto equal = usable(BinaryOperator::Equal, x, y, true);
    if (!equal || !*equal)
        return equal;
    auto less = usable(BinaryOperator::Less, x, y, true);
    if (!less || !*less)
        return less;
    auto otherwise = categories.value(at, returns, "greater");
    if (!otherwise)
        return otherwise.failure();
    if (*category == ComparisonCategory::Partial) {
        auto greater = usable(BinaryOperator::Less, y, x, true);
        if (!greater || !*greater)
            return greater;
        auto unordered = categories.value(at, returns, "unordered");
        if (!unordered)
            return unordered.failure();
        Expression last = new (context)
            ConditionalChoice(at, **greater, *otherwise, *unordered,
                              otherwise->type(), otherwise->category());
        otherwise = last;
    }
    auto if_less = categories.value(at, returns, "less");
    if (!if_less)
        return if_less.failure();
    /* (clang names the strong category's member equal here) */
    const char *equal_name = "equivalent";
    if (*category == ComparisonCategory::Strong)
        equal_name = "equal";
    auto if_equal = categories.value(at, returns, equal_name);
    if (!if_equal)
        return if_equal.failure();
    Expression ordered = new (context) ConditionalChoice(
        at, **less, *if_less, *otherwise, if_less->type(), if_less->category());
    Expression all =
        new (context) ConditionalChoice(at, **equal, *if_equal, ordered,
                                        if_equal->type(), if_equal->category());
    auto made = InitializationRules(context).copy_initialize(type, all);
    if (!made)
        return made.failure();
    return Optional<Expression>(*made);
}

/* [class.spaceship]/3: "If no such index exists, V is
   static_cast<R>(std::strong_ordering::equal)" */
Checked ComparisonRules::finish_three_way(ScratchFrame<Statement> &statements,
                                          Type returns)
{
    ComparisonCategoryRules categories(context);
    auto strong = categories.needed(at, ComparisonCategory::Strong);
    if (!strong)
        return strong.failure();
    auto equal = categories.value(at, *strong, "equal");
    if (!equal)
        return equal.failure();
    auto value = converted(*equal, returns);
    if (!value)
        return value.failure();
    auto made = InitializationRules(context).copy_initialize(returns, **value);
    if (!made)
        return made.failure();
    statements.append(new (context) ReturnNode(at, *made));
    return done;
}

/* [class.compare.secondary]/2: "defined as deleted if overload resolution
   ..., as applied to x @ y, does not result in a usable candidate, or the
   candidate selected by overload resolution is not a rewritten candidate.
   Otherwise, the operator function yields x @ y": !(x == y), or
   (x <=> y) @ 0 ([over.match.oper]/8) */
Checked ComparisonRules::secondary(ScratchFrame<Statement> &statements,
                                   Name name, Expression x, Expression y,
                                   Compared &so_far)
{
    BinaryOperator op = operator_named(name);
    Optional<Expression> result;
    /* ("applied to x @ y": another function than this one is chosen, which
       is no rewritten candidate, or is as good as this one, which is no
       candidate itself, [impl.clang]) */
    {
        Deeper operand_only(context.within.unevaluated);
        uint32_t refused = context.refusals();
        Diagnostics::Trap trap(context);
        auto chosen = ExpressionRules(context).binary_values(at, op, x, y);
        trap.answered();
        bool call = chosen && (chosen->kind() == ExpressionKind::Call ||
                               chosen->kind() == ExpressionKind::MemberCall);
        bool other = call && chosen->called().name() == name &&
                     !(chosen->called().index() == *context.comparing);
        if (other || (!chosen && context.refusals() == refused)) {
            so_far.is_deleted = true;
            return done;
        }
    }
    if (op == BinaryOperator::NotEqual) {
        auto equal = usable(BinaryOperator::Equal, x, y, true);
        if (!equal)
            return equal.failure();
        if (*equal) {
            auto negated = ExpressionRules(context).unary_values(
                at, UnaryOperator::Not, **equal);
            if (!negated)
                return negated.failure();
            result = *negated;
        }
    } else {
        auto order = usable(BinaryOperator::ThreeWay, x, y, false);
        if (!order)
            return order.failure();
        if (*order) {
            Expression zero = new (context)
                LiteralExpression(at, Type::fundamental(FundamentalType::Int),
                                  0, LiteralCategory::Integer);
            auto compared = usable(op, **order, zero, true);
            if (!compared)
                return compared.failure();
            result = *compared;
        }
    }
    if (!result) {
        so_far.is_deleted = true;
        return done;
    }
    statements.append(new (context) ReturnNode(at, *result));
    return done;
}

} // namespace cplusplus::sema2
