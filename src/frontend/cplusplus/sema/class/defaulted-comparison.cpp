/*
 * defaulted-comparison.cpp: [class.compare.default] a defaulted comparison
 * operator function, declared as a friend of its class (class/friend.cpp
 * calls defaulted_equality_declared) or as a member.
 */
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
bool SemanticAnalysis::defaulted_equality_declared(EntityIndex c, uint32_t name,
                                                   QualifiedType type)
{
    const struct Type &f = type_table[type.unqualified()];
    bool three_way = name == operator_name(PreprocessingOpOrPunc::Spaceship);
    if ((name != operator_name(PreprocessingOpOrPunc::EqualEqual) &&
         name != operator_name(PreprocessingOpOrPunc::ExclamationEqual) &&
         !three_way) ||
        f.kind != Type::Kind::Function || f.variadic || f.parameter_count != 2)
        return false;
    if (three_way && !comparison_category(f.operand) &&
        !(f.operand == placeholder_type(false)))
        return false;
    if (!three_way && fundamental_of(f.operand) != FundamentalType::Bool)
        return false;
    CheckedSpan<const QualifiedType> parameters =
        type_table.parameters(type.unqualified());
    QualifiedType object =
        QualifiedType::make(entity_table[c].type.unqualified(), cv_none);
    QualifiedType reference =
        QualifiedType::make(type_table.lvalue_reference_to(QualifiedType::make(
                                object.unqualified(), cv_const)),
                            cv_none);
    return parameters[0] == parameters[1] &&
           (parameters[0] == object || parameters[0] == reference);
}

void SemanticAnalysis::note_defaulted_equality(EntityIndex c, EntityIndex f)
{
    CheckedSpan<const QualifiedType> parameters =
        type_table.parameters(entity_table[f].type.unqualified());
    /* a member's one parameter, a friend's two; [ext:clang_type_traits] no
       member that is not public counts */
    if (parameters.empty() || (entity_table[f].nonstatic_member &&
                               entity_table[f].access != Access::Public))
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
 * [class.compare.secondary]/1: "A secondary comparison operator @ for a
 * class C ... a defaulted != operator function is defined as deleted if
 * the == is not usable, otherwise x != y is !(x == y) ([class.compare.
 * secondary]/2)": the body returns !(x == y) on the whole objects, as a
 * bool prvalue; constexpr when that is potentially constant and the
 * parameters are literal ([class.compare.default]/3).
 */
AnalysisResult
SemanticAnalysis::defaulted_inequality(TokenIndex at,
                                       const OwnedArray<uint32_t> &parameters,
                                       bool of_class, SemanticIndex &block)
{
    if (parameters.size() != 2u)
        return not_supported_because(
            current_declaration, "class.compare.secondary",
            "a defaulted != without exactly two parameters");
    std::array<ExpressionMeaning, 2> sides;
    ExpressionMeaning equal;
    size_t issued = diagnostics.messages.size();
    for (size_t k = 0; k < 2; k++) {
        AnalysisResult r = AnalysisResult::WellFormed;
        if (of_class && k == 0)
            r = this_object(at, sides[k]);
        else
            r = named_entity(at, entity_index_in(parameters[k]), sides[k],
                             false);
        VTRY(r2, r);
    }
    AnalysisResult compared =
        binary_of(current_declaration, at, PreprocessingOpOrPunc::EqualEqual,
                  SyntaxElement(), sides[0], SyntaxElement(), sides[1], equal);
    if (compared == AnalysisResult::IllFormed) {
        diagnostics.discard_since(issued);
        entity_table[last_declared].deleted = true;
        OwnedArray<SemanticIndex> none;
        block = block_statement(at, none);
        return AnalysisResult::WellFormed;
    }
    VTRY(r3, compared);
    /* [expr.unary.op]/9: the contextually converted operand negated */
    VTRY(r4, contextual_bool(current_declaration, equal));
    equal.value = !equal.value;
    equal.node =
        expression_node(SemanticNode::Kind::Unary, equal, at, equal.node, 0,
                        PreprocessingOpOrPunc::Exclamation);
    bool literal = true;
    for (size_t k = 0; k < parameters.size(); k++)
        if (!(of_class && k == 0) &&
            literal_type(entity_table[entity_index_in(parameters[k])].type) !=
                Constness::Constant)
            literal = false;
    VTRY(c2, constexpr_compatible(current_declaration,
                                  literal && potential_constant(equal.node) !=
                                                 Constness::NotConstant));
    OwnedArray<SemanticIndex> statements;
    statements.append(
        statement_node(SemanticNode::Kind::ReturnStatement, at, equal.node));
    block = block_statement(at, statements);
    return AnalysisResult::WellFormed;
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
    if (potential_constant(compared.node) == Constness::NotConstant)
        constant = false;
    /* the variable c of type R, initialized by the comparison */
    EntityIndex v = make_automatic_variable(current_scope, 0, category);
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

/*
 * [class.spaceship]/2: "Otherwise, the return value is static_cast<R>(0
 * <=> 0)", the category's `equal` (`equivalent` for the weak and partial
 * orderings); the body is the statements the subobjects made, then that
 * return.  Implicitly constexpr as ==.
 */
AnalysisResult SemanticAnalysis::defaulted_three_way_end(
    TokenIndex at, const OwnedArray<uint32_t> &parameters, bool of_class,
    QualifiedType category, OwnedArray<SemanticIndex> &statements,
    bool constant, bool equality_compatible, SemanticIndex &block)
{
    EntityIndex c = type_table[category.unqualified()].entity;
    const char *name = "equivalent";
    if (comparison_category(category) == 1)
        name = "equal";
    bool ambiguous = false;
    EntityIndex e = class_member_lookup(
        c, tokens.pp.identifier(name, static_cast<uint32_t>(strlen(name))) + 1,
        ambiguous);
    if (!e || ambiguous)
        return not_supported_because(
            current_declaration, "class.spaceship",
            "a comparison category type without the expected result member");
    ExpressionMeaning value;
    VTRY(r, named_entity(at, e, value, false));
    VTRY_VALUE(result, initialize_with(current_declaration, value, category,
                                       InitForm::Copy));
    statements.append(
        statement_node(SemanticNode::Kind::ReturnStatement, at, result.node));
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
        const Entity &f = entity_table[semantics[callee].entity_a()];
        return f.kind == Entity::Kind::Function && !f.constexpr_ &&
               !f.instantiation;
    }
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
    EntityIndex c = k.entity;
    EntityIndex scope = entity_table[c].enclosing;
    uint32_t std_name = tokens.pp.identifier("std", 3) + 1;
    /* in namespace std, perhaps in an inline namespace of it */
    while (scope && is_namespace(scope) && entity_table[scope].name &&
           entity_table[scope].name != std_name)
        scope = entity_table[scope].enclosing;
    if (!scope || !is_namespace(scope))
        return 0;
    uint32_t n = entity_table[c].name;
    if (n == tokens.pp.identifier("strong_ordering", 15) + 1)
        return 1;
    if (n == tokens.pp.identifier("weak_ordering", 13) + 1 ||
        n == tokens.pp.identifier("partial_ordering", 16) + 1)
        return 2;
    return 0;
}

/* whether the defaulted comparison being declared, of class c, invokes
   nothing that can throw: no noexcept-specifier, no base class, members
   that are fundamental types or pointers (or arrays of them), and a result
   of bool, auto or a comparison category */
bool SemanticAnalysis::cannot_throw_comparison(EntityIndex c)
{
    for (TokenIndex t = current_declaration.first_token();
         t < current_declaration.end_token(); t++)
        if (tokens[t].kind == TokenKind::Keyword &&
            syntax_parser.keyword_of(tokens[t]) == StandardKeyword::Noexcept)
            return false;
    QualifiedType returned =
        type_table[entity_table[last_declared].type.unqualified()].operand;
    if (!(returned == placeholder_type(false)) &&
        fundamental_of(returned) != FundamentalType::Bool &&
        !comparison_category(returned))
        return false;
    const Entity &x = entity_table[c];
    if (x.details().base_count)
        return false;
    for (EntityIndex member : members_of(x)) {
        QualifiedType t = entity_table[member].type;
        while (type_table[t.unqualified()].kind == Type::Kind::Array)
            t = type_table[t.unqualified()].operand;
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
    EntityIndex compared = defaulted_comparison;
    ScopedValue<EntityIndex> clear_compared(defaulted_comparison, 0);
    const Entity x = entity_table[compared];
    entity_table[last_declared].inline_ = true;
    entity_table[last_declared].compares_scalars =
        cannot_throw_comparison(compared);
    declared_constexpr = entity_table[last_declared].constexpr_;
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
        operator_name(PreprocessingOpOrPunc::ExclamationEqual))
        return defaulted_inequality(at, parameters, of_class, block);
    /* [class.eq]/3: the expanded list of subobjects: the direct base
       classes in order, then the members ([class.compare.default]/6) */
    if (class_of(compared).has_virtual_bases())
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
        category =
            type_table[entity_table[last_declared].type.unqualified()].operand;
        if (category == placeholder_type(false)) {
            const char *cname = "strong_ordering";
            for (EntityIndex mem : members_of(x)) {
                if (!entity_table[mem].name && entity_table[mem].bit_field)
                    continue;
                if (is_floating(entity_table[mem].type))
                    cname = "partial_ordering";
            }
            EntityIndex std_ns =
                entity_table.find(0, tokens.pp.identifier("std", 3) + 1);
            EntityIndex cat_e = 0;
            if (std_ns && is_namespace(std_ns))
                cat_e =
                    lookup_in_namespace(
                        std_ns, tokens.pp.identifier(cname, strlen(cname)) + 1,
                        LookupFilter::Types)
                        .entity;
            if (!cat_e || entity_table[cat_e].kind != Entity::Kind::ClassType)
                return not_supported_because(
                    current_declaration, "class.spaceship",
                    "deduced defaulted operator<=> without <compare>");
            category = QualifiedType::make(
                entity_table[cat_e].type.unqualified(), cv_none);
            entity_table[last_declared].type =
                replace_placeholder(entity_table[last_declared].type, category);
            function_state.deduced = true;
            function_state.returns = category;
        }
    }
    AnalysisResult sub_result = AnalysisResult::WellFormed;
    bool stopped = false;
    if (Optional<sema::Class> cls = as_class(compared)) {
        cls->for_each_direct_subobject([&](const DirectSubobject &sub) {
            EntityIndex base = 0;
            EntityIndex member = 0;
            QualifiedType type = sub.type;
            if (sub.is_base) {
                base = sub.entity;
                type = entity_table[base].type;
            } else {
                member = sub.member;
            }
            std::array<ExpressionMeaning, 2> sides;
            size_t issued = diagnostics.messages.size();
            for (size_t k = 0; k < 2; k++) {
                AnalysisResult r = AnalysisResult::WellFormed;
                if (of_class && k == 0)
                    r = this_object(at, sides[k]);
                else
                    r = named_entity(at, entity_index_in(parameters[k]),
                                     sides[k], false);
                if (r == AnalysisResult::WellFormed && base)
                    r = to_base(at, base, sides[k]);
                else if (r == AnalysisResult::WellFormed)
                    r = member_access(at, member, sides[k]);
                if (r != AnalysisResult::WellFormed) {
                    sub_result = r;
                    stopped = true;
                    return false;
                }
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
                stopped = true;
                return false;
            }
            if (r != AnalysisResult::WellFormed) {
                sub_result = r;
                stopped = true;
                return false;
            }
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
            return true;
        });
    }
    if (stopped)
        return sub_result;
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
                                  literal && potential_constant(all.node) !=
                                                 Constness::NotConstant));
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
bool SemanticAnalysis::defaulted_member_equality(EntityIndex c, SyntaxElement d,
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
    if (r != AnalysisResult::WellFormed || !m.has_id || m.qualifier ||
        !m.operator_function || m.aligned ||
        (m.implemented != PreprocessingOpOrPunc::EqualEqual &&
         m.implemented != PreprocessingOpOrPunc::ExclamationEqual &&
         m.implemented != PreprocessingOpOrPunc::Spaceship) ||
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
    if (three_way && !comparison_category(f.operand) &&
        !(f.operand == placeholder_type(false)))
        return false;
    if (!three_way && fundamental_of(f.operand) != FundamentalType::Bool)
        return false;
    const struct Type &first =
        type_table[type_table.parameters(type.unqualified())[0].unqualified()];
    return first.kind == Type::Kind::LvalueReference &&
           first.operand == QualifiedType::make(
                                entity_table[c].type.unqualified(), cv_const);
}

/*
 * [class.compare.default]/1: the class C whose comparison operator
 * function f is (==, != or <=>): C when f is a member of C, the class of
 * f's first parameter (const C& or C) when f is a friend of it; 0 for
 * another function.
 */
EntityIndex SemanticAnalysis::defaulted_comparison_class(EntityIndex f)
{
    const Entity &e = entity_table[f];
    if (e.name != operator_name(PreprocessingOpOrPunc::EqualEqual) &&
        e.name != operator_name(PreprocessingOpOrPunc::ExclamationEqual) &&
        e.name != operator_name(PreprocessingOpOrPunc::Spaceship))
        return {};
    if (entity_table[e.enclosing].kind == Entity::Kind::ClassType)
        return e.enclosing;
    auto parameters = type_table.parameters(e.type.unqualified());
    if (parameters.size() != 2)
        return {};
    QualifiedType t = parameters[0];
    if (type_table[t.unqualified()].kind == Type::Kind::LvalueReference)
        t = type_table[t.unqualified()].operand;
    const struct Type &k = type_table[t.unqualified()];
    if (k.kind != Type::Kind::ClassType)
        return {};
    EntityIndex c = k.entity;
    if (friend_naming(f, [&](EntityIndex granting) { return granting == c; }))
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
AnalysisResult SemanticAnalysis::defaulted_comparison_signature(SyntaxRef n,
                                                                EntityIndex f,
                                                                EntityIndex c)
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
    QualifiedType self =
        QualifiedType::make(entity_table[c].type.unqualified(), cv_none);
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

} // namespace cplusplus
