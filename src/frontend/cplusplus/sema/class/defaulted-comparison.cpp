/*
 * defaulted-comparison.cpp: [class.compare.default] a defaulted comparison
 * operator function, declared as a friend of its class (class/friend.cpp
 * calls defaulted_equality_declared) or as a member.
 */
#include <algorithm>
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus
{

/*
 * [class.compare.default]/1: "A defaulted comparison operator function
 * ([over.binary]) for some class C shall be a non-template function that
 * is ... a friend of C having either two parameters of type const C& or
 * two parameters of type C."  [class.eq]/1: "A defaulted equality
 * operator function shall have a declared return type bool."  The
 * friend operator== of a class without base classes is analysed.
 */
bool SemanticAnalysis::defaulted_equality_declared(sema::Class c, uint32_t name,
                                                   QualifiedType type)
{
    const struct Type &f = type_table[type.unqualified()];
    bool three_way = name == operator_name(PreprocessingOpOrPunc::Spaceship);
    if (!comparison_operator_name(name) || f.kind != Type::Kind::Function ||
        f.variadic || f.parameter_count != 2)
        return false;
    if (three_way && !comparison_category(f.operand) &&
        !(f.operand == placeholder_type(false)))
        return false;
    if (!three_way && fundamental_of(f.operand) != FundamentalType::Bool)
        return false;
    CheckedSpan<const QualifiedType> parameters =
        type_table.parameters(type.unqualified());
    QualifiedType object = QualifiedType::make(c.type().unqualified(), cv_none);
    QualifiedType reference =
        QualifiedType::make(type_table.lvalue_reference_to(QualifiedType::make(
                                object.unqualified(), cv_const)),
                            cv_none);
    return parameters[0] == parameters[1] &&
           (parameters[0] == object || parameters[0] == reference);
}

void SemanticAnalysis::note_defaulted_equality(sema::Class c, sema::Function f)
{
    CheckedSpan<const QualifiedType> parameters = signature(f).parameters();
    /* a member's one parameter, a friend's two; [ext:clang_type_traits] no
       member that is not public counts */
    if (parameters.empty() ||
        (entity_table[f].nonstatic_member && f.access() != Access::Public))
        return;
    Type::Kind kind = type_table[parameters[0].unqualified()].kind;
    if (kind == Type::Kind::LvalueReference)
        entity_table[c].defaulted_equality_by_reference = true;
    else
        entity_table[c].defaulted_equality_by_value = true;
}

/*
 * [class.eq]/3: "comparing corresponding elements x_i and y_i in the
 * expanded lists of subobjects": an array member's elements are the
 * subobjects ([class.compare.default]/6), compared in index order; every
 * other subobject by ==.  The comparisons are joined by && into all
 * ([expr.log.and]); deleted set when one is ill-formed ([class.eq]/2).
 */
AnalysisResult SemanticAnalysis::compare_subobjects(
    TokenIndex at, QualifiedType type, ExpressionMeaning x, ExpressionMeaning y,
    ExpressionMeaning &all, bool &any, bool &deleted,
    Optional<OwnedArray<SemanticIndex> &> statements, QualifiedType category,
    bool &constant)
{
    /* a copy: array_element interns types, which moves the table */
    const struct Type t = type_table[type.unqualified()];
    if (t.kind == Type::Kind::Array) {
        if (!t.bound_known || t.variable_bound || t.bound > 64)
            return not_supported_because(
                current_declaration, "class.compare.default",
                "a defaulted comparison of an array member of unknown or "
                "variable bound or more than 64 elements");
        for (uint64_t i = 0; i < t.bound; i++) {
            ExpressionMeaning ex = x, ey = y;
            VTRY(r, array_element(current_declaration, at, ex, i));
            VTRY(r2, array_element(current_declaration, at, ey, i));
            VTRY(r3,
                 compare_subobjects(at, t.operand, ex, ey, all, any, deleted,
                                    statements, category, constant));
            if (deleted)
                return AnalysisResult::WellFormed;
        }
        return AnalysisResult::WellFormed;
    }
    if (statements)
        return three_way_step(at, x, y, deleted, *statements, category,
                              constant);
    ExpressionMeaning equal;
    AnalysisResult compared =
        binary_of(current_declaration, at, PreprocessingOpOrPunc::EqualEqual,
                  SyntaxElement(), x, SyntaxElement(), y, equal);
    if (compared == AnalysisResult::IllFormed) {
        deleted = true;
        return AnalysisResult::WellFormed;
    }
    VTRY(r, compared);
    /* a bool prvalue each ([class.eq]/2) */
    if (any) {
        if (all.evaluation == Constness::NotConstant)
            equal.evaluation = Constness::NotConstant;
        equal.node = expression_node(SemanticNode::Kind::LogicalAnd, equal, at,
                                     all.node, equal.node);
    }
    all = equal;
    any = true;
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.fct.def.default]/3: "An explicitly-defaulted function that is not
 * defined as deleted may be declared constexpr or consteval only if it is
 * constexpr-compatible ([class.compare.default])", before C++23's
 * P2448R2; the function is implicitly constexpr when it is
 * ([class.compare.default]/3).
 */
AnalysisResult SemanticAnalysis::constexpr_compatible(SyntaxRef n,
                                                      bool compatible)
{
    entity_table[last_declared].constexpr_ = compatible;
    entity_table[last_declared].constexpr_implicit = !declared_constexpr;
    if (compatible || !declared_constexpr ||
        tokens.files.behavior.has(
            LanguageFeature::ConstexprWithoutConstantResult))
        return AnalysisResult::WellFormed;
    entity_table[last_declared].constexpr_ = true;
    return ill_formed(n,
                      "an explicitly-defaulted function that is not "
                      "constexpr-compatible shall not be declared constexpr",
                      "dcl.fct.def.default");
}

/*
 * [class.compare.secondary]/1: "A secondary comparison operator is a
 * relational operator ([expr.rel]) or the != operator."  /2: "The
 * operator function with parameters x and y is defined as deleted if
 * overload resolution ..., as applied to x @ y, does not result in a
 * usable candidate ...  Otherwise, the operator function yields x @ y":
 * x @ y rewritten, !(x == y) for != and (x <=> y) @ 0 for a relational
 * operator ([over.match.oper]/8), on the whole objects, as a bool
 * prvalue; constexpr when that is potentially constant and the
 * parameters are literal ([class.compare.default]/3).
 */
AnalysisResult
SemanticAnalysis::defaulted_secondary(TokenIndex at,
                                      const OwnedArray<uint32_t> &parameters,
                                      bool of_class, SemanticIndex &block)
{
    if (parameters.size() != 2u)
        return not_supported_because(
            current_declaration, "class.compare.secondary",
            "a defaulted secondary comparison without exactly two parameters");
    uint32_t name = entity_table[last_declared].name;
    PreprocessingOpOrPunc op = PreprocessingOpOrPunc::EqualEqual;
    PreprocessingOpOrPunc relation = PreprocessingOpOrPunc::Less;
    for (PreprocessingOpOrPunc r : std::array{
             PreprocessingOpOrPunc::Less, PreprocessingOpOrPunc::LessEqual,
             PreprocessingOpOrPunc::Greater,
             PreprocessingOpOrPunc::GreaterEqual})
        if (name == operator_name(r)) {
            op = PreprocessingOpOrPunc::Spaceship;
            relation = r;
        }
    std::array<ExpressionMeaning, 2> sides;
    ExpressionMeaning equal;
    size_t issued = diagnostics.messages.size();
    for (size_t k = 0; k < 2; k++) {
        AnalysisResult r = AnalysisResult::WellFormed;
        if (of_class && k == 0)
            r = this_object(at, sides[k]);
        else
            r = named_entity(at, declared_of(entity_index_in(parameters[k])),
                             sides[k], false);
        VTRY(r2, r);
    }
    AnalysisResult compared = AnalysisResult::WellFormed;
    {
        /* an inaccessible or deleted operator makes this one deleted
           (/2): not an error where it is declared */
        DiagnosticsSuppressed hush(diagnostics);
        compared = binary_of(current_declaration, at, op, SyntaxElement(),
                             sides[0], SyntaxElement(), sides[1], equal);
        if (compared == AnalysisResult::WellFormed &&
            op == PreprocessingOpOrPunc::Spaceship) {
            /* (x <=> y) @ 0 */
            ExpressionMeaning ordered = equal;
            ExpressionMeaning zero =
                integer_constant(FundamentalType::Int, 0, at);
            zero.zero_literal = true;
            compared =
                binary_of(current_declaration, at, relation, SyntaxElement(),
                          ordered, SyntaxElement(), zero, equal);
        }
    }
    if (compared == AnalysisResult::IllFormed) {
        diagnostics.discard_since(issued);
        entity_table[last_declared].deleted = true;
        OwnedArray<SemanticIndex> none;
        block = block_statement(at, none);
        return AnalysisResult::WellFormed;
    }
    VTRY(r3, compared);
    VTRY(r4, contextual_bool(current_declaration, equal));
    if (op == PreprocessingOpOrPunc::EqualEqual) {
        /* [expr.unary.op]/9: the contextually converted operand negated */
        equal.value = !equal.value;
        equal.node =
            expression_node(SemanticNode::Kind::Unary, equal, at, equal.node, 0,
                            PreprocessingOpOrPunc::Exclamation);
    }
    bool literal = true;
    for (size_t k = 0; k < parameters.size(); k++)
        if (!(of_class && k == 0) &&
            literal_type(entity_table[entity_index_in(parameters[k])].type) !=
                Constness::Constant)
            literal = false;
    VTRY(c2, constexpr_compatible(current_declaration,
                                  literal &&
                                      potential_constant(equal.node) !=
                                          Constness::NotConstant &&
                                      !calls_non_constexpr(equal.node)));
    /* [except.spec]/7: its implicit exception specification is
       non-throwing unless the comparison it makes calls a function that is
       not */
    if (entity_table[last_declared].exceptions.allows ==
        ExceptionSpecification::Allowance::Implicit) {
        bool non_throwing = !may_throw_comparison(equal.node);
        Entity &f = entity_table[last_declared];
        /* (its members' comparisons are not what it calls) */
        f.compares_scalars = f.compares_scalars && non_throwing;
        f.exceptions.allows = ExceptionSpecification::Allowance::All;
        if (non_throwing)
            f.exceptions.allows = ExceptionSpecification::Allowance::None;
        if (non_throwing && tokens.files.behavior.has(
                                LanguageFeature::ExceptionSpecificationInType))
            f.type = QualifiedType::make(
                type_table.function_non_throwing(f.type.unqualified(), true),
                f.type.cv());
    }
    OwnedArray<SemanticIndex> statements;
    statements.append(
        statement_node(SemanticNode::Kind::ReturnStatement, at, equal.node));
    block = block_statement(at, statements);
    return AnalysisResult::WellFormed;
}

/* whether the comparison node may exit by an exception: a call of a
   function whose specification is not non-throwing, or a node of another
   kind than the operators, conversions, names and constants of a
   secondary comparison's x @ y */
bool SemanticAnalysis::may_throw_comparison(SemanticIndex node) const
{
    const SemanticNode &x = semantics[node];
    switch (x.kind) {
    case SemanticNode::Kind::Constant:
    case SemanticNode::Kind::Entity:
        return false;
    /* (a defaulted <=>'s statements) */
    case SemanticNode::Kind::Block: {
        auto block = x.as<SemanticNode::Kind::Block>();
        NodeList items = semantics.nodes(block.statements_first());
        for (uint32_t k = 0; k < block.statements_count(); k++)
            if (may_throw_comparison(items[k]))
                return true;
        return false;
    }
    case SemanticNode::Kind::ReturnStatement:
        return may_throw_comparison(
            x.as<SemanticNode::Kind::ReturnStatement>().operand());
    case SemanticNode::Kind::DeclarationStatement:
        return may_throw_comparison(
            x.as<SemanticNode::Kind::DeclarationStatement>().initializer());
    case SemanticNode::Kind::IfStatement: {
        auto chosen = x.as<SemanticNode::Kind::IfStatement>();
        if (may_throw_comparison(chosen.condition()) ||
            may_throw_comparison(chosen.substatement()))
            return true;
        return chosen.otherwise() && may_throw_comparison(chosen.otherwise());
    }
    case SemanticNode::Kind::Conversion:
        return may_throw_comparison(
            x.as<SemanticNode::Kind::Conversion>().operand());
    case SemanticNode::Kind::Member:
        return may_throw_comparison(
            x.as<SemanticNode::Kind::Member>().object());
    case SemanticNode::Kind::Address:
        return may_throw_comparison(
            x.as<SemanticNode::Kind::Address>().operand());
    case SemanticNode::Kind::BindReference:
        return may_throw_comparison(
            x.as<SemanticNode::Kind::BindReference>().operand());
    case SemanticNode::Kind::Indirection:
        return may_throw_comparison(
            x.as<SemanticNode::Kind::Indirection>().operand());
    case SemanticNode::Kind::InitializerList: {
        auto list = x.as<SemanticNode::Kind::InitializerList>();
        NodeList items = semantics.nodes(list.elements_first());
        for (uint32_t k = 0; k < list.elements_count(); k++)
            if (may_throw_comparison(items[k]))
                return true;
        return false;
    }
    case SemanticNode::Kind::Conditional: {
        auto chosen = x.as<SemanticNode::Kind::Conditional>();
        return may_throw_comparison(chosen.condition()) ||
               may_throw_comparison(chosen.when_true()) ||
               may_throw_comparison(chosen.when_false());
    }
    /* (the copy of a comparison category value: its implicit constructor
       is non-throwing, [except.spec]/7) */
    case SemanticNode::Kind::Construct: {
        auto built = x.as<SemanticNode::Kind::Construct>();
        if (built.constructor() && !entity_table[built.constructor()].implicit)
            return true;
        NodeList items = semantics.nodes(built.arguments_first());
        for (uint32_t k = 0; k < built.arguments_count(); k++)
            if (may_throw_comparison(items[k]))
                return true;
        return false;
    }
    case SemanticNode::Kind::Unary:
        return may_throw_comparison(
            x.as<SemanticNode::Kind::Unary>().operand());
    case SemanticNode::Kind::Binary:
        return may_throw_comparison(
                   x.as<SemanticNode::Kind::Binary>().left()) ||
               may_throw_comparison(x.as<SemanticNode::Kind::Binary>().right());
    case SemanticNode::Kind::Call: {
        auto call = x.as<SemanticNode::Kind::Call>();
        SemanticIndex callee = call.callee();
        if (semantics[callee].kind == SemanticNode::Kind::Conversion)
            callee = semantics[callee]
                         .as<SemanticNode::Kind::Conversion>()
                         .operand();
        if (semantics[callee].kind != SemanticNode::Kind::Entity)
            return true;
        const sema::Declared f_handle = semantics[callee].declared_a();
        const Entity &f = f_handle.entity();
        if (f.exceptions.allows != ExceptionSpecification::Allowance::None &&
            !type_table[f.type.unqualified()].non_throwing)
            return true;
        if (call.object() && may_throw_comparison(call.object()))
            return true;
        NodeList items = semantics.nodes(call.arguments_first());
        for (uint32_t k = 0; k < call.arguments_count(); k++)
            if (may_throw_comparison(items[k]))
                return true;
        return false;
    }
    default:
        return true;
    }
}

/*
 * [class.spaceship]/2: "Let R be the declared return type.  The operator
 * function is defined as deleted if ... overload resolution ... x_i <=>
 * y_i ... cannot be converted to R.  Otherwise the return value is the
 * first x_i <=> y_i, converted to R, that is not equal to 0"; the
 * statements `R c = x_i <=> y_i; if (c != 0) return c;` for one
 * subobject.
 */
AnalysisResult
SemanticAnalysis::three_way_step(TokenIndex at, ExpressionMeaning x,
                                 ExpressionMeaning y, bool &deleted,
                                 OwnedArray<SemanticIndex> &statements,
                                 QualifiedType category, bool &constant)
{
    ExpressionMeaning compared;
    size_t issued = diagnostics.messages.size();
    AnalysisResult r =
        binary_of(current_declaration, at, PreprocessingOpOrPunc::Spaceship,
                  SyntaxElement(), x, SyntaxElement(), y, compared);
    /* [class.spaceship]/1: with no usable x_i <=> y_i and R a standard
       comparison category, the synthesized three-way comparison of == and
       < (no synthesis for another R: deleted) */
    if (r == AnalysisResult::IllFormed && comparison_category(category) &&
        !declares_three_way(x.type)) {
        diagnostics.discard_since(issued);
        r = synthesized_three_way(at, x, y, category, compared);
    }
    if (r == AnalysisResult::WellFormed &&
        compared.type.unqualified() != category.unqualified())
        r = implicit_conversion(current_declaration, compared, category, false);
    if (r == AnalysisResult::IllFormed) {
        /* no usable <=> or a result not convertible to R: deleted
           ([class.spaceship]/2), but a subobject with only < and == is
           compared by the synthesized three-way comparison ([class.spaceship]/3,
           [expr.spaceship]): not analysed */
        diagnostics.discard_since(issued);
        return not_supported_because(
            current_declaration, "class.spaceship",
            "a defaulted <=> where a subobject's <=> is unusable or does not "
            "convert to the result type");
    }
    VTRY(r1, r);
    if (potential_constant(compared.node) == Constness::NotConstant ||
        calls_non_constexpr(compared.node))
        constant = false;
    /* the variable c of type R, initialized by the comparison */
    sema::Variable v = make_automatic_variable(current_scope, 0, category);
    VTRY_VALUE(initial, initialize_with(current_declaration, compared, category,
                                        InitForm::Copy));
    entity_table[v].definition = initial.node;
    SemanticIndex declaration = statement_node(
        SemanticNode::Kind::DeclarationStatement, at, v.index(), initial.node);
    ExpressionMeaning variable;
    VTRY(r2b, named_entity(at, v, variable, false));
    ExpressionMeaning zero = integer_constant(FundamentalType::Int, 0, at);
    zero.zero_literal = true;
    ExpressionMeaning unequal, returned = variable;
    VTRY(r3, binary_of(current_declaration, at,
                       PreprocessingOpOrPunc::ExclamationEqual, SyntaxElement(),
                       variable, SyntaxElement(), zero, unequal));
    VTRY_VALUE(result, initialize_with(current_declaration, returned, category,
                                       InitForm::Copy));
    statements.append(declaration);
    statements.append(statement_node(
        SemanticNode::Kind::IfStatement, at, unequal.node,
        statement_node(SemanticNode::Kind::ReturnStatement, at, result.node)));
    return AnalysisResult::WellFormed;
}

/* the value name (less, equal, ...) of the comparison category type
   source, as a prvalue of the category type category (by static_cast when
   they differ): its node */
AnalysisResult SemanticAnalysis::category_value(TokenIndex at,
                                                QualifiedType category,
                                                QualifiedType source,
                                                const char *name,
                                                SemanticIndex &out)
{
    const sema::Class c = class_of(source);
    bool ambiguous = false;
    const Optional<sema::Declared> e =
        class_member_lookup(c,
                            tokens.files.identifiers.intern(
                                name, static_cast<uint32_t>(strlen(name))) +
                                1,
                            ambiguous);
    if (!e || ambiguous)
        return not_supported_because(
            current_declaration, "class.spaceship",
            "a comparison category type without the expected result member");
    ExpressionMeaning value;
    VTRY(r, named_entity(at, e.value(), value, false));
    if (source.unqualified() != category.unqualified()) {
        AnalysisResult converted =
            explicit_conversion(SyntaxRef(current_declaration), category, value,
                                CastKinds{CastKind::Static});
        if (converted != AnalysisResult::WellFormed)
            return converted;
    }
    VTRY_VALUE(result, initialize_with(current_declaration, value, category,
                                       InitForm::Copy));
    out = result.node;
    return AnalysisResult::WellFormed;
}

/*
 * [class.spaceship]/1: "The synthesized three-way comparison of type R
 * ... of glvalues a and b of the same type is defined as follows: ... if R
 * is strong_ordering or weak_ordering: a == b ? R::equal (equivalent) : a
 * < b ? R::less : R::greater; partial_ordering: a == b ?
 * R::equivalent : a < b ? R::less : b < a ? R::greater : R::unordered;
 * otherwise the synthesized three-way comparison is not defined" (then
 * deleted, [class.spaceship]/2): that conditional expression, in out.
 */
AnalysisResult SemanticAnalysis::synthesized_three_way(TokenIndex at,
                                                       ExpressionMeaning x,
                                                       ExpressionMeaning y,
                                                       QualifiedType category,
                                                       ExpressionMeaning &out)
{
    const bool partial = comparison_category_name(category, "partial_ordering");
    const bool strong = comparison_category_name(category, "strong_ordering");
    /* the tests a == b, a < b, b < a and the values they choose, the last
       value the one chosen when every test is false */
    std::array<ExpressionMeaning, 3> tests;
    const std::array<PreprocessingOpOrPunc, 3> ops = {
        PreprocessingOpOrPunc::EqualEqual, PreprocessingOpOrPunc::Less,
        PreprocessingOpOrPunc::Less};
    std::array<const char *, 4> names = {"equivalent", "less", "greater",
                                         "unordered"};
    if (strong)
        names[0] = "equal";
    size_t count = 2;
    if (partial)
        count = 3;
    for (size_t k = 0; k < count; k++) {
        size_t issued = diagnostics.messages.size();
        AnalysisResult r = AnalysisResult::WellFormed;
        {
            DiagnosticsSuppressed hush(diagnostics);
            if (k == 2)
                r = binary_of(current_declaration, at, ops[k], SyntaxElement(),
                              y, SyntaxElement(), x, tests[k]);
            else
                r = binary_of(current_declaration, at, ops[k], SyntaxElement(),
                              x, SyntaxElement(), y, tests[k]);
            if (r == AnalysisResult::WellFormed)
                r = contextual_bool(current_declaration, tests[k]);
        }
        diagnostics.discard_since(issued);
        /* (deleted when no == or < is usable, but whether it is not, or a
           <=> was not yet usable (its return type not deduced) or not
           found, is not known here) */
        if (r == AnalysisResult::IllFormed)
            return not_supported_because(
                current_declaration, "class.spaceship",
                "a defaulted <=> whose subobject has no usable <=>, == or <");
        VTRY(tested, r);
    }
    /* built from the innermost: the value when every test is false */
    SemanticIndex value;
    VTRY(last, category_value(at, category, category, names[count], value));
    for (size_t k = count; k-- > 0;) {
        SemanticIndex chosen;
        VTRY(v, category_value(at, category, category, names[k], chosen));
        ExpressionMeaning m;
        m.type = QualifiedType::make(category.unqualified(), cv_none);
        m.category = ValueCategory::Prvalue;
        m.evaluation = Constness::Unknown;
        const NodeOperands third = {.c = value};
        value = expression_node(SemanticNode::Kind::Conditional, m, at,
                                tests[k].node, chosen, 0, &third);
        m.node = value;
        out = m;
    }
    return AnalysisResult::WellFormed;
}

/* std::strong_ordering, beside the comparison category type category */
Optional<QualifiedType>
SemanticAnalysis::strong_ordering_beside(QualifiedType category)
{
    if (comparison_category_name(category, "strong_ordering"))
        return category;
    const sema::Class c = class_of(type_table[category.unqualified()].entity);
    Optional<sema::Declared> found = find_declared(
        c.enclosing().index(),
        tokens.files.identifiers.intern("strong_ordering", 15) + 1);
    if (!found || entity_table[found].kind != Entity::Kind::ClassType)
        return {};
    return QualifiedType::make(entity_table[found].type.unqualified(), cv_none);
}

/* whether the comparison category type t is std::NAME */
bool SemanticAnalysis::comparison_category_name(QualifiedType t,
                                                const char *name)
{
    const struct Type &k = type_table[t.unqualified()];
    return k.kind == Type::Kind::ClassType &&
           class_of(k.entity).name() ==
               tokens.files.identifiers.intern(
                   name, static_cast<uint32_t>(strlen(name))) +
                   1;
}

/*
 * [class.spaceship]/2: "Otherwise, the return value is
 * static_cast<R>(std::strong_ordering::equal)"; the body is the statements
 * the subobjects made, then that return.  Implicitly constexpr as ==.
 */
AnalysisResult SemanticAnalysis::defaulted_three_way_end(
    TokenIndex at, const OwnedArray<uint32_t> &parameters, bool of_class,
    QualifiedType category, OwnedArray<SemanticIndex> &statements,
    bool constant, bool equality_compatible, SemanticIndex &block)
{
    Optional<QualifiedType> strong = strong_ordering_beside(category);
    if (!strong)
        return not_supported_because(
            current_declaration, "class.spaceship",
            "a comparison category type without std::strong_ordering");
    SemanticIndex equal;
    VTRY(r, category_value(at, category, strong.value(), "equal", equal));
    statements.append(
        statement_node(SemanticNode::Kind::ReturnStatement, at, equal));
    bool literal = constant;
    for (size_t k = 0; k < parameters.size(); k++)
        if (!(of_class && k == 0) &&
            literal_type(entity_table[entity_index_in(parameters[k])].type) !=
                Constness::Constant)
            literal = false;
    VTRY(c3, constexpr_compatible(current_declaration,
                                  literal && literal_type(category) ==
                                                 Constness::Constant));
    /* [class.compare.default]/5: the == declared with it is declared
       constexpr as it is, and an explicitly-defaulted function that is not
       constexpr-compatible shall not be ([dcl.fct.def.default]/3) */
    if (declared_constexpr && !(literal && equality_compatible) &&
        !tokens.files.behavior.has(
            LanguageFeature::ConstexprWithoutConstantResult))
        return ill_formed(current_declaration,
                          "the implicitly declared == of a defaulted <=> is "
                          "defaulted, and constexpr only if it is "
                          "constexpr-compatible",
                          "class.compare.default");
    block = block_statement(at, statements);
    /* [except.spec]/7: its implicit exception specification is
       non-throwing unless a comparison it makes calls a function that is
       not (a member's as a friend's: none written) */
    if (!entity_table[last_declared].exceptions.written) {
        bool non_throwing = !may_throw_comparison(block);
        Entity &f = entity_table[last_declared];
        f.exceptions.allows = ExceptionSpecification::Allowance::All;
        if (non_throwing)
            f.exceptions.allows = ExceptionSpecification::Allowance::None;
        if (non_throwing && tokens.files.behavior.has(
                                LanguageFeature::ExceptionSpecificationInType))
            f.type = QualifiedType::make(
                type_table.function_non_throwing(f.type.unqualified(), true),
                f.type.cv());
    }
    return AnalysisResult::WellFormed;
}

bool SemanticAnalysis::calls_non_constexpr(SemanticIndex node) const
{
    const SemanticNode &x = semantics[node];
    switch (x.kind) {
    case SemanticNode::Kind::LogicalAnd:
        return calls_non_constexpr(
                   x.as<SemanticNode::Kind::LogicalAnd>().left()) ||
               calls_non_constexpr(
                   x.as<SemanticNode::Kind::LogicalAnd>().right());
    case SemanticNode::Kind::Conversion:
        return calls_non_constexpr(
            x.as<SemanticNode::Kind::Conversion>().operand());
    case SemanticNode::Kind::Call: {
        auto call_node = x.as<SemanticNode::Kind::Call>();
        SemanticIndex callee = call_node.callee();
        if (semantics[callee].kind == SemanticNode::Kind::Conversion)
            callee = semantics[callee]
                         .as<SemanticNode::Kind::Conversion>()
                         .operand();
        if (semantics[callee].kind != SemanticNode::Kind::Entity)
            return false;
        const sema::Declared f_handle = semantics[callee].declared_a();
        const Entity &f = f_handle.entity();
        if (f.kind == Entity::Kind::Function && !f.constexpr_ &&
            !f.instantiation)
            return true;
        /* (x <=> y) @ 0: the comparison the object, or an argument, makes */
        if (call_node.object() && calls_non_constexpr(call_node.object()))
            return true;
        NodeList items = semantics.nodes(call_node.arguments_first());
        for (uint32_t k = 0; k < call_node.arguments_count(); k++)
            if (calls_non_constexpr(items[k]))
                return true;
        return false;
    }
    case SemanticNode::Kind::Conditional: {
        auto chosen = x.as<SemanticNode::Kind::Conditional>();
        return calls_non_constexpr(chosen.condition()) ||
               calls_non_constexpr(chosen.when_true()) ||
               calls_non_constexpr(chosen.when_false());
    }
    case SemanticNode::Kind::Unary:
        return calls_non_constexpr(x.as<SemanticNode::Kind::Unary>().operand());
    case SemanticNode::Kind::Binary:
        return calls_non_constexpr(x.as<SemanticNode::Kind::Binary>().left()) ||
               calls_non_constexpr(x.as<SemanticNode::Kind::Binary>().right());
    default:
        return false;
    }
}

/*
 * [cmp.categories]: 1 when t is std::strong_ordering, 2 for
 * std::weak_ordering and std::partial_ordering, else 0.
 */
int SemanticAnalysis::comparison_category(QualifiedType t)
{
    const struct Type &k = type_table[t.unqualified()];
    if (k.kind != Type::Kind::ClassType)
        return 0;
    const sema::Class c = class_of(t);
    sema::Scope scope = c.enclosing();
    uint32_t std_name = tokens.files.identifiers.intern("std", 3) + 1;
    /* in namespace std, perhaps in an inline namespace of it */
    while (!scope.is_global() && is_namespace(declared_or_none(scope)) &&
           scope.name() && scope.name() != std_name)
        scope = scope.parent();
    if (scope.is_global() || !scope.namespace_scope())
        return 0;
    uint32_t n = c.name();
    if (n == tokens.files.identifiers.intern("strong_ordering", 15) + 1)
        return 1;
    if (n == tokens.files.identifiers.intern("weak_ordering", 13) + 1 ||
        n == tokens.files.identifiers.intern("partial_ordering", 16) + 1)
        return 2;
    return 0;
}

/* whether the defaulted comparison being declared, of class c, invokes
   nothing that can throw: no noexcept-specifier, no base class, members
   that are fundamental types or pointers (or arrays of them), and a result
   of bool, auto or a comparison category */
bool SemanticAnalysis::cannot_throw_comparison(sema::Class c)
{
    for (TokenIndex t = current_declaration.first_token();
         t < current_declaration.end_token(); t++)
        if (tokens[t].kind == TokenKind::Keyword &&
            syntax_parser.keyword_of(tokens[t]) == StandardKeyword::Noexcept)
            return false;
    QualifiedType returned = signature(index_of(last_declared)).result();
    if (!(returned == placeholder_type(false)) &&
        fundamental_of(returned) != FundamentalType::Bool &&
        !comparison_category(returned))
        return false;
    const Entity &x = entity_table[c];
    if (x.details().base_count)
        return false;
    for (sema::Field member : c.members()) {
        QualifiedType t = member.type();
        t = element_type(t);
        Type::Kind k = type_table[t.unqualified()].kind;
        if (k != Type::Kind::Fundamental && k != Type::Kind::Pointer)
            return false;
    }
    return true;
}

/*
 * [class.eq]/3: "The return value V of a defaulted == operator function
 * with parameters x and y is determined by comparing corresponding
 * elements x_i and y_i in the expanded lists of subobjects for x and y
 * (in increasing index order) until the first index i where x_i == y_i
 * yields a result value which, when contextually converted to bool,
 * yields false.  If no such index exists, V is true.  Otherwise, V is
 * false."  The body: return x.m0 == y.m0 && x.m1 == y.m1 ...; for the
 * class's bases and non-static data members.
 */
AnalysisResult SemanticAnalysis::defaulted_equality(
    TokenIndex at, const OwnedArray<uint32_t> &parameters, SemanticIndex &block)
{
    const sema::Class compared = defaulted_comparison.value();
    ScopedValue<Optional<sema::Class>> clear_compared(defaulted_comparison, {});
    entity_table[last_declared].inline_ = true;
    const sema::Class compared_class = compared;
    entity_table[last_declared].compares_scalars =
        cannot_throw_comparison(compared_class);
    declared_constexpr = entity_table[last_declared].constexpr_ &&
                         !entity_table[last_declared].constexpr_implicit;
    /* (provisionally: a body analysis does not complete is a function not
       known to be non-constexpr) */
    entity_table[last_declared].constexpr_ = true;
    /* a member's first parameter entity is its object */
    bool of_class =
        entity_table[last_declared].kind == Entity::Kind::Function &&
        entity_table[last_declared].enclosing == compared;
    if (parameters.size() != 2u)
        return not_supported_because(
            current_declaration, "class.compare.default",
            "a defaulted comparison without exactly two parameters");
    bool three_way = entity_table[last_declared].name ==
                     operator_name(PreprocessingOpOrPunc::Spaceship);
    if (entity_table[last_declared].name ==
            operator_name(PreprocessingOpOrPunc::ExclamationEqual) ||
        relational_operator_name(entity_table[last_declared].name))
        return defaulted_secondary(at, parameters, of_class, block);
    /* [class.compare.default]/2: "A defaulted comparison operator function
       for class C is defined as deleted if any non-static data member of C
       is of reference type or C has variant members" (a union's, or an
       anonymous union's; an anonymous struct's members are C's) */
    if (reference_or_variant_member(compared)) {
        entity_table[last_declared].deleted = true;
        OwnedArray<SemanticIndex> none;
        block = block_statement(at, none);
        return AnalysisResult::WellFormed;
    }
    /* [class.eq]/3: the expanded list of subobjects: the direct base
       classes in order, then the members ([class.compare.default]/6) */
    if (compared.has_virtual_bases())
        return not_supported_because(
            current_declaration, "class.compare.default",
            "a defaulted comparison of a class with virtual bases");
    ExpressionMeaning all;
    bool any = false, deleted = false;
    QualifiedType category;
    OwnedArray<SemanticIndex> statements;
    bool constant = true;
    /* [class.compare.default]/5: the == a defaulted <=> declares compares
       the same subobjects by == */
    ExpressionMeaning equal_all;
    bool equal_any = false, equal_deleted = false, equal_known = true;
    bool equality_constant = true;
    if (three_way) {
        category = signature(index_of(last_declared)).result();
        if (category == placeholder_type(false)) {
            const char *cname = "strong_ordering";
            for (sema::Field mem : compared.members()) {
                if (!mem.name() && mem.bit_field())
                    continue;
                if (is_floating(mem.type()))
                    cname = "partial_ordering";
            }
            Optional<sema::Class> cat_class;
            const Optional<sema::Scope> std_ = std_scope();
            if (std_) {
                const Optional<sema::Declared> found =
                    lookup_in_namespace(
                        std_.value(),
                        tokens.files.identifiers.intern(cname, strlen(cname)) +
                            1,
                        LookupFilter::Types)
                        .entity;
                if (found)
                    cat_class = found->as_class();
            }
            if (!cat_class)
                return not_supported_because(
                    current_declaration, "class.spaceship",
                    "deduced defaulted operator<=> without <compare>");
            category =
                QualifiedType::make(cat_class->type().unqualified(), cv_none);
            entity_table[last_declared].type =
                replace_placeholder(entity_table[last_declared].type, category);
            function_state.deduced = true;
            function_state.returns = category;
        }
    }
    for (sema::Field e : compared_class.direct_subobjects()) {
        bool is_base = entity_table[e].base_subobject;
        QualifiedType type = e.type();
        std::array<ExpressionMeaning, 2> sides;
        size_t issued = diagnostics.messages.size();
        for (size_t k = 0; k < 2; k++) {
            AnalysisResult r = AnalysisResult::WellFormed;
            if (of_class && k == 0)
                r = this_object(at, sides[k]);
            else
                r = named_entity(at,
                                 declared_of(entity_index_in(parameters[k])),
                                 sides[k], false);
            if (r == AnalysisResult::WellFormed && is_base)
                r = to_base(at, base_class_of(e), sides[k]);
            else if (r == AnalysisResult::WellFormed)
                r = member_access(at, e, sides[k]);
            VTRY(side, r);
        }
        Optional<OwnedArray<SemanticIndex> &> collected;
        if (three_way)
            collected = statements;
        AnalysisResult r = AnalysisResult::WellFormed;
        {
            /* an inaccessible comparison operator is one more that does not
               work ([class.eq]/2): not an error where it is declared */
            DiagnosticsSuppressed hush(diagnostics);
            r = compare_subobjects(at, type, sides[0], sides[1], all, any,
                                   deleted, collected, category, constant);
        }
        if (r == AnalysisResult::IllFormed)
            deleted = true;
        if (deleted) {
            /* [class.eq]/2: "A defaulted == operator function for class C
           is defined as deleted if ... overload resolution as applied
           to find the corresponding == operator ... results in an
           ambiguity or a function that is deleted or inaccessible":
           not an error where it is declared */
            diagnostics.discard_since(issued);
            entity_table[last_declared].deleted = true;
            OwnedArray<SemanticIndex> none;
            block = block_statement(at, none);
            return AnalysisResult::WellFormed;
        }
        VTRY(compared_well, r);
        if (three_way && equal_known && !equal_deleted) {
            size_t before = diagnostics.messages.size();
            bool unused = true;
            AnalysisResult q = compare_subobjects(
                at, type, sides[0], sides[1], equal_all, equal_any,
                equal_deleted, none_value, category, unused);
            diagnostics.discard_since(before);
            if (q != AnalysisResult::WellFormed)
                equal_known = false;
        }
    }
    if (three_way) {
        if (equal_known && !equal_deleted && equal_any &&
            calls_non_constexpr(equal_all.node))
            equality_constant = false;
        return defaulted_three_way_end(at, parameters, of_class, category,
                                       statements, constant, equality_constant,
                                       block);
    }
    /* [class.eq]/3: "If no such index exists, V is true": a class with no
       subobject to compare */
    if (!any)
        all = integer_constant(FundamentalType::Bool, 1, at);
    /* [class.compare.default]/3: "A defaulted comparison operator function
       is constexpr-compatible if it satisfies the requirements for a
       constexpr function": its parameters are of literal types and each
       comparison it makes may be a constant expression; it is then
       implicitly constexpr ([dcl.fct.def.default]/3) */
    bool literal = true;
    for (size_t k = 0; k < parameters.size(); k++)
        if (!(of_class && k == 0) &&
            literal_type(entity_table[entity_index_in(parameters[k])].type) !=
                Constness::Constant)
            literal = false;
    VTRY(c1, constexpr_compatible(current_declaration,
                                  literal &&
                                      potential_constant(all.node) !=
                                          Constness::NotConstant &&
                                      !(any && calls_non_constexpr(all.node))));
    statements.append(
        statement_node(SemanticNode::Kind::ReturnStatement, at, all.node));
    block = block_statement(at, statements);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus

namespace cplusplus
{

/*
 * [class.compare.default]/1: a member function of C with one parameter of
 * type const C& and the cv-qualifier const, declared in the class with
 * = default: the declarator of member_declaration n of class c, whether it
 * is such an operator==, the only defaulted comparison analysed as a
 * member.  [class.eq]/1: its declared return type is bool.
 */
bool SemanticAnalysis::defaulted_member_equality(sema::Class c, SyntaxElement d,
                                                 const Specified &s)
{
    if (!s.has_type || s.typedef_ || s.static_ || s.extern_ || s.virtual_ ||
        s.friend_ || s.explicit_ || s.declares_class || s.aligned)
        return false;
    QualifiedType type = s.type;
    DeclaratorMeaning m;
    function_cv = cv_none;
    function_ref = RefQualifier::None;
    in_member_declarator = true;
    function_parameters.clear();
    AnalysisResult r = declarator(current_declaration, d, type, m);
    in_member_declarator = false;
    if (r != AnalysisResult::WellFormed || !m.has_id ||
        !m.qualifier.is_global() || !m.operator_function || m.aligned ||
        !comparison_operator_name(operator_name(m.implemented)) ||
        function_cv != cv_const || function_ref != RefQualifier::None)
        return false;
    for (const ParameterMeaning &parameter : function_parameters)
        if (parameter.default_argument)
            return false;
    const struct Type &f = type_table[type.unqualified()];
    if (f.kind != Type::Kind::Function || f.variadic ||
        f.parameter_count != 1 || f.operand.cv())
        return false;
    bool three_way = m.implemented == PreprocessingOpOrPunc::Spaceship;
    /* (another return type R is a static_cast<R> of the subobjects' <=>,
       [class.spaceship]/1, not followed; whatever R, the function is
       deleted when [class.compare.default]/2 makes it so: a reference
       member declared before it stays one) */
    if (three_way && !comparison_category(f.operand) &&
        !(f.operand == placeholder_type(false)) &&
        !(f.operand.cv() == cv_none &&
          type_table[f.operand.unqualified()].kind == Type::Kind::Fundamental &&
          reference_or_variant_member(c)))
        return false;
    if (!three_way && fundamental_of(f.operand) != FundamentalType::Bool)
        return false;
    const struct Type &first =
        type_table[type_table.parameters(type.unqualified())[0].unqualified()];
    return first.kind == Type::Kind::LvalueReference &&
           first.operand ==
               QualifiedType::make(c.type().unqualified(), cv_const);
}

/*
 * [class.compare.default]/1: the class C whose comparison operator
 * function f is (==, != or <=>): C when f is a member of C, the class of
 * f's first parameter (const C& or C) when f is a friend of it; 0 for
 * another function.
 */
Optional<sema::Class>
SemanticAnalysis::defaulted_comparison_class(sema::Function f)
{
    const Entity &e = entity_table[f];
    if (!comparison_operator_name(e.name))
        return {};
    if (entity_table[e.enclosing].kind == Entity::Kind::ClassType)
        return e.enclosing.as_class();
    auto parameters = type_table.parameters(e.type.unqualified());
    if (parameters.size() != 2)
        return {};
    QualifiedType t = parameters[0];
    if (type_table[t.unqualified()].kind == Type::Kind::LvalueReference)
        t = type_table[t.unqualified()].operand;
    const struct Type &k = type_table[t.unqualified()];
    if (k.kind != Type::Kind::ClassType)
        return {};
    const Optional<sema::Class> c = as_class(t);
    if (!c)
        return {};
    if (friend_naming(f, [&](sema::Class granting) { return granting == *c; }))
        return c;
    return {};
}

/*
 * [class.compare.default]/1: "A defaulted comparison operator function
 * ([over.binary]) for some class C shall be a non-template function that
 * is a non-static member or friend of C and is either a non-static const
 * non-volatile member of C having one parameter of type const C& and
 * either no ref-qualifier or the ref-qualifier &, or a friend of C having
 * either two parameters of type const C& or two parameters of type C";
 * [class.eq]/1: == has the declared return type bool.  Of f, defaulted
 * outside its class c (n).
 */
AnalysisResult
SemanticAnalysis::defaulted_comparison_signature(SyntaxRef n, sema::Function f,
                                                 sema::Class c)
{
    const Entity &e = entity_table[f];
    const struct Type &t = type_table[e.type.unqualified()];
    auto parameters = type_table.parameters(e.type.unqualified());
    for (QualifiedType p : parameters)
        if (depends_on_template_parameter(p))
            return not_supported_because(
                n, "class.compare.default",
                "a defaulted comparison of a template's member");
    if (e.explicit_object)
        return not_supported_because(
            n, "class.compare.default",
            "a defaulted comparison with an explicit object parameter");
    QualifiedType self = QualifiedType::make(c.type().unqualified(), cv_none);
    QualifiedType by_reference =
        QualifiedType::make(type_table.lvalue_reference_to(QualifiedType::make(
                                self.unqualified(), cv_const)),
                            cv_none);
    bool member = e.enclosing == c;
    bool fits = false;
    if (member)
        fits = parameters.size() == 1 && parameters[0] == by_reference &&
               e.member_cv == cv_const &&
               (e.member_ref == RefQualifier::None ||
                e.member_ref == RefQualifier::Lvalue);
    else
        fits = parameters.size() == 2 && parameters[0] == parameters[1] &&
               (parameters[0] == by_reference || parameters[0] == self);
    if (!fits)
        return ill_formed(n,
                          "a defaulted comparison operator function shall "
                          "be a const member with one parameter of type "
                          "const C& or a friend with two parameters of type "
                          "const C& or C",
                          "class.compare.default");
    if (e.name != operator_name(PreprocessingOpOrPunc::Spaceship) &&
        fundamental_of(t.operand) != FundamentalType::Bool)
        return ill_formed(n,
                          "a defaulted equality operator function shall "
                          "have the declared return type bool",
                          "class.eq");
    return AnalysisResult::WellFormed;
}

/* [class.compare.default]/1: the comparison operators that may be defaulted: ==, !=, <=> and the
   relational operators ([over.binary]) */
bool SemanticAnalysis::relational_operator_name(uint32_t name)
{
    return name == operator_name(PreprocessingOpOrPunc::Less) ||
           name == operator_name(PreprocessingOpOrPunc::LessEqual) ||
           name == operator_name(PreprocessingOpOrPunc::Greater) ||
           name == operator_name(PreprocessingOpOrPunc::GreaterEqual);
}

bool SemanticAnalysis::comparison_operator_name(uint32_t name)
{
    return relational_operator_name(name) ||
           name == operator_name(PreprocessingOpOrPunc::EqualEqual) ||
           name == operator_name(PreprocessingOpOrPunc::ExclamationEqual) ||
           name == operator_name(PreprocessingOpOrPunc::Spaceship);
}

/*
 * [class.compare.default]/1: "A defaulted comparison operator function
 * ([over.binary]) for some class C shall be a non-template function that
 * is ... a non-static member or friend of C and is either a non-static
 * const non-volatile member of C having one parameter of type const C&
 * and either no ref-qualifier or the ref-qualifier &, or a friend of C
 * having either two parameters of type const C& or two parameters of
 * type C"; [class.eq]/1 and [class.compare.secondary]/1: == and a
 * secondary operator have the declared return type bool.  What the
 * declaration of type `type` (a member's or a friend's) breaks, or "" when
 * it breaks none of them.
 */
const char *
SemanticAnalysis::defaulted_comparison_misfit(sema::Class c, uint32_t name,
                                              QualifiedType type, bool member,
                                              Qualifiers cv, RefQualifier ref)
{
    const struct Type &f = type_table[type.unqualified()];
    if (f.kind != Type::Kind::Function)
        return "";
    if (member && cv.has(cv_volatile))
        return "a defaulted comparison operator function shall not be volatile";
    if (member && !cv.has(cv_const))
        return "a defaulted comparison operator function that is a member "
               "shall be const";
    if (member && ref == RefQualifier::Rvalue)
        return "a defaulted comparison operator function that is a member "
               "has no ref-qualifier or the ref-qualifier &";
    QualifiedType self = QualifiedType::make(c.type().unqualified(), cv_none);
    QualifiedType by_reference =
        QualifiedType::make(type_table.lvalue_reference_to(QualifiedType::make(
                                self.unqualified(), cv_const)),
                            cv_none);
    CheckedSpan<const QualifiedType> parameters =
        type_table.parameters(type.unqualified());
    for (QualifiedType p : parameters)
        if (depends_on_template_parameter(p))
            return "";
    bool fits = false;
    if (member)
        fits = parameters.size() == 1 &&
               (parameters[0] == by_reference || parameters[0] == self);
    else
        fits = parameters.size() == 2 && parameters[0] == parameters[1] &&
               (parameters[0] == by_reference || parameters[0] == self);
    if (!fits && !f.variadic)
        return "a defaulted comparison operator function's parameters are "
               "one of type const C& (a member's) or two of type const C& "
               "or two of type C (a friend's)";
    if (name != operator_name(PreprocessingOpOrPunc::Spaceship) &&
        fundamental_of(f.operand) != FundamentalType::Bool &&
        !depends_on_template_parameter(f.operand))
        return "a defaulted == or secondary comparison operator function "
               "has the declared return type bool";
    return "";
}

/* [class.compare.default]/2: whether c has a non-static data member of
   reference type or a variant member */
bool SemanticAnalysis::reference_or_variant_member(sema::Class c)
{
    /* (a union's members are variant members: one with none has none) */
    return std::ranges::any_of(c.members(), [&](sema::Field member) {
        if (c.is_union())
            return true;
        Type::Kind k = type_table[member.type().unqualified()].kind;
        if (k == Type::Kind::LvalueReference ||
            k == Type::Kind::RvalueReference)
            return true;
        if (k != Type::Kind::ClassType)
            return false;
        Optional<sema::Class> inner =
            as_class(type_table[member.type().unqualified()].entity);
        return inner && inner->is_anonymous() &&
               reference_or_variant_member(inner.value());
    });
}

/* whether an operator<=> is declared for the type t: a member of its
   class or a function (a friend among them) of the class's namespace.
   [class.spaceship]/1's synthesis is for x <=> y that has no usable
   function, which a declared one may be without being viable; only a type
   with none is synthesized here */
bool SemanticAnalysis::declares_three_way(QualifiedType t)
{
    const struct Type &k = type_table[t.unqualified()];
    if (k.kind != Type::Kind::ClassType)
        return true;
    uint32_t name = operator_name(PreprocessingOpOrPunc::Spaceship);
    if (entity_table.find(k.entity, name))
        return true;
    for (sema::Scope s = scope_at(entity_table[k.entity].enclosing);
         !s.is_global(); s = s.parent())
        if (entity_table.find(s, name))
            return true;
    return static_cast<bool>(entity_table.find(0, name));
}

} // namespace cplusplus
