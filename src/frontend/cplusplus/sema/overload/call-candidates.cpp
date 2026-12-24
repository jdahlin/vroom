/*
 * call-candidates.cpp: [over.match.call] Function call syntax, with
 * [over.call.func] Call to named function.
 *
 * [over.match.call]/1: "In a function call
 *     postfix-expression ( expression-list_opt )
 * if the postfix-expression names at least one function or function
 * template, overload resolution is applied as specified in
 * [over.call.func]."  [over.call.func]/1: "Of interest in [over.call.func]
 * are only those function calls in which the postfix-expression ultimately
 * contains an id-expression that denotes one or more functions.  Such a
 * postfix-expression, perhaps nested arbitrarily deep in parentheses, has
 * one of the following forms:
 *     postfix-expression . id-expression
 *     postfix-expression -> id-expression
 *     primary-expression
 * These represent two syntactic subcategories of function calls: qualified
 * function calls and unqualified function calls."
 *
 * The name in parentheses is not analysed: overload resolution applies to
 * the name directly the postfix-expression (callee_name).
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [over.match.funcs]/2: the functions as candidates of one overload
 * resolution; member: each takes the implied object argument first;
 * first_arguments (parallel to candidates, as template_candidates fills it):
 * 0, a function has no template arguments.
 */
void SemanticAnalysis::function_candidates(
    const OwnedArray<sema::Function> &functions, bool member,
    OwnedArray<OverloadCandidate> &candidates,
    Optional<OwnedArray<uint32_t> &> first_arguments) const
{
    for (sema::Function f : functions) {
        OverloadCandidate c;
        c.function = f;
        c.type = entity_table[f].type;
        c.member = member;
        c.late = late_candidates_in &&
                 declared_past_horizon(f, late_candidates_in.value());
        candidates.append(c);
        if (first_arguments)
            first_arguments.value().append(0);
    }
}

/* the token of the name the postfix-expression of a call is, 0 if it is
   none of [over.call.func]/1's forms */
TokenIndex SemanticAnalysis::callee_name(SyntaxElement c) const
{
    /* [expr.prim.paren]/1: a parenthesized member function expression
       (e.g. (assm->movaps)(...)) still designates the callee. */
    bool parenthesized = false;
    while (c.is(SyntaxKind::PrimaryExpression) && c.size() == 3 &&
           first_element(c.elements())
               .is(PreprocessingOpOrPunc::LeftParenthesis) &&
           first_element(c.elements(2))
               .is(PreprocessingOpOrPunc::RightParenthesis)) {
        c = first_element(c.elements(1));
        parenthesized = true;
    }
    /* [basic.lookup.argdep]/1: (f)(x) has no argument-dependent lookup, so
       a parenthesized plain name is no callee name */
    if (parenthesized && c.is_token())
        return {};
    if (c.is_token()) {
        if (c.is_identifier())
            return c.token();
        return {};
    }
    if (c.is(SyntaxKind::OperatorFunctionId))
        return c.first_token();
    if (c.is(SyntaxKind::QualifiedId) && c.size() >= 2) {
        SyntaxElement rhs = c.back();
        if (rhs.is_token() && rhs.is_identifier())
            return rhs.token();
        if (SyntaxElement name = rhs.simple_template_id().template_name())
            return name.token();
        if (rhs.is(SyntaxKind::OperatorFunctionId))
            return rhs.first_token();
    }
    if (c.is(SyntaxKind::PostfixExpression) && c.size() == 3 &&
        (first_element(c.elements(1))
             .is(PreprocessingOpOrPunc::Dot, PreprocessingOpOrPunc::Arrow))) {
        if (first_element(c.elements(2)).is_identifier())
            return first_element(c.elements(2)).token();
        if (first_element(c.elements(2)).is(SyntaxKind::QualifiedId))
            return callee_name(first_element(c.elements(2)));
    }
    /* x.f<T> and x.template f<T> */
    if (c.is(SyntaxKind::PostfixExpression) && c.size() >= 3 &&
        (first_element(c.elements(1))
             .is(PreprocessingOpOrPunc::Dot, PreprocessingOpOrPunc::Arrow))) {
        SyntaxElement id = last_element(c.elements());
        if ((c.size() == 3 ||
             (c.size() == 4 &&
              first_element(c.elements(2)).is(StandardKeyword::Template))) &&
            id.simple_template_id().template_name())
            return id.simple_template_id().template_name().token();
        if ((c.size() == 3 ||
             (c.size() == 4 &&
              first_element(c.elements(2)).is(StandardKeyword::Template))) &&
            id.is(SyntaxKind::TemplateId) &&
            first_element(id.elements()).operator_function_id())
            return first_element(id.elements())
                .operator_function_id()
                .operator_keyword()
                .token();
    }
    if (c.is(SyntaxKind::PostfixExpression) && c.size() == 3 &&
        (first_element(c.elements(1))
             .is(PreprocessingOpOrPunc::Dot, PreprocessingOpOrPunc::Arrow)) &&
        first_element(c.elements(2)).operator_function_id())
        return first_element(c.elements(2))
            .operator_function_id()
            .operator_keyword()
            .token();
    return {};
}

/*
 * [over.call.func]/2: "In qualified function calls, the function is named by
 * an id-expression preceded by an -> or . operator. ... the construct A->B
 * is rewritten as (*A).B.  ... the function declarations found by that
 * lookup constitute the set of candidate functions.  The argument list is
 * the expression-list in the call augmented by the addition of the implied
 * object argument as in a qualified function call."  /3: "In unqualified
 * function calls, the function is named by a primary-expression.  The
 * function declarations found by name lookup ([basic.lookup]) constitute the
 * set of candidate functions. ... If the keyword this is in scope and refers
 * to class T, or a derived class of T, then the implied object argument is
 * (*this)."
 *
 * The callee f (an entity node, or a bound member function whose object's
 * address is object) is made the best viable function of the set; the
 * arguments are analysed into early.
 */
AnalysisResult SemanticAnalysis::resolve_call(
    SyntaxRef n, const OwnedArray<SyntaxElement> &arguments,
    OwnedArray<ExpressionMeaning> &early, const OwnedArray<sema::Function> &set,
    SemanticIndex object, ExpressionMeaning &f)
{
    /* the use of the name lookup resolved: it is claimed to find the
       function chosen (what clang's referencedDecl is), none until then */
    /* f's node, fetched at each use: analysing the arguments and
       choosing the function add nodes, which may move semantics' */
    auto callee = [&]() -> const SemanticNode & { return semantics[f.node]; };
    TokenIndex callee_at = callee().at;
    size_t use_count = name_uses.size();
    size_t use = latest_use(callee_at);
    const NameUse *uses = name_uses.data();
    if (use < use_count)
        for (sema::Function e : set)
            if (index_of(uses[use].entity) == e) {
                name_uses[use].entity = {};
                break;
            }
    /* [over.ics.list]/10: scalar parameters convert through the sole list
       element; class parameters retain their braced initializer. */
    for (size_t i = 0; i < early.size(); i++)
        if (!early[i].node && !early[i].overload_name &&
            !arguments[i].is(SyntaxKind::BracedInitList))
            return not_supported_because(
                n, "over.over",
                "a call argument with no value that is not a braced-init-list");
    for (size_t i = early.size(); i < arguments.size(); i++) {
        ExpressionMeaning e;
        /* [over.over]/1: an overload set's name as an argument stays the
           set; best_viable_function converts it for each candidate's
           parameter (overload_set_sequence) and call_with resolves it */
        bool is_set = overload_set_operand(arguments[i], e);
        if (!is_set && !arguments[i].is(SyntaxKind::BracedInitList)) {
            VTRY(r, passed_expression(arguments[i], e));
        }
        early.append(e);
    }
    for (size_t i = 0; i < arguments.size(); i++) {
        if (!arguments[i].is(SyntaxKind::BracedInitList))
            continue;
        bool has_scalar_parameter = false;
        for (sema::Function e : set) {
            const sema::FunctionType ft = signature(e);
            if (i >= ft.parameter_count())
                continue;
            QualifiedType parameter = signature(e).parameters()[i];
            Type::Kind k = type_table[parameter.unqualified()].kind;
            has_scalar_parameter |=
                k == Type::Kind::Pointer || k == Type::Kind::Enumeration ||
                (k == Type::Kind::Fundamental &&
                 fundamental_of(parameter) != FundamentalType::Void);
        }
        if (!has_scalar_parameter)
            continue;
        OwnedArray<SyntaxElement> clauses;
        OwnedArray<uint32_t> packs;
        DesignationSet designations;
        VTRY(listed, list_clauses(arguments[i], clauses, packs, designations));
        if (designations.any || clauses.size() != 1 ||
            clauses[0].is(SyntaxKind::BracedInitList))
            continue;
        ExpressionMeaning element;
        VTRY(r, expansion_expression(clauses[0], packs[0], element));
        early[i] = element;
    }
    /* [over.call.func]/3: an unqualified call in a non-static member
       function whose set has a non-static member of its class or a base
       (a static one found first): the implied object argument is (*this) */
    SemanticIndex implicit_this = {};
    if (!object && semantics[f.node].kind == SemanticNode::Kind::Entity &&
        has_this_object()) {
        const Optional<sema::Class> from = current_class();
        for (sema::Function e : set) {
            sema::Scope in = entity_table[e].enclosing;
            bool ambiguous = false;
            if (!entity_table[e].nonstatic_member || !from ||
                (in != from->index() &&
                 !base_step(from, in.to_class(), ambiguous)) ||
                ambiguous)
                continue;
            ExpressionMeaning self;
            VTRY(t, this_pointer(callee_at, self));
            implicit_this = self.node;
            break;
        }
    }
    if (implicit_this)
        object = implicit_this;
    ExpressionMeaning implied;
    if (object) {
        /* the implied object argument, the object expression the address
           is of: its category selects among ref-qualified overloads
           ([over.match.funcs]/4-5) */
        implied.type = type_table[semantics[object].type.unqualified()].operand;
        implied.category = ValueCategory::Lvalue;
        if (semantics[object].kind == SemanticNode::Kind::Address)
            implied.category = semantics[semantics[object]
                                             .as<SemanticNode::Kind::Address>()
                                             .operand()]
                                   .category;
    }
    OwnedArray<OverloadCandidate> candidates;
    /* [over.match.funcs]/2: "the set of candidate functions can contain
       both member and non-member functions to be resolved against the
       same argument list"; /4: "For static member functions, the
       implicit object parameter is considered to match any object"
       (object_sequence); a call without an object is made of the
       non-static ones' with no implied argument too, and the chosen one is
       refused below ([class.mfct.non-static]/3) */
    function_candidates(set, false, candidates);
    size_t chosen = 0;
    Optional<const ExpressionMeaning &> implied_object;
    if (object)
        implied_object = implied;
    VTRY(r, best_viable_function(n, candidates, implied_object, early, chosen,
                                 none_value, true, arguments));
    sema::Function c = set[chosen];
    /* -fcxx-prefix-checked */
    note_chosen(c);
    /* [dcl.spec.auto]/12: the return type of the function chosen is
       deduced from its body: the candidates' were not */
    if (entity_table[c].kind == Entity::Kind::Function &&
        contains_placeholder(signature(c).result())) {
        VTRY(u, undeduced_use(n.first_token(), function_or_variable_of(c)));
    }
    /* [class.mfct.non-static]/1: with
       no object and no this, a non-static member function chosen is
       called without an object */
    if (entity_table[c].nonstatic_member && !object && !has_this_object())
        return ill_formed(n,
                          "a call to a non-static member function without "
                          "an object argument",
                          "class.mfct.non-static");
    if (entity_table[c].nonstatic_member && !object)
        /* a non-static member function chosen for a call without an object
           ([class.mfct.non-static]/3, ill-formed): not analysed */
        return not_supported_because(n, "over.match.funcs",
                                     "a call whose chosen member's staticness "
                                     "does not match the object argument");
    bool static_with_object = !entity_table[c].nonstatic_member && object;
    if (static_with_object)
        object = {};
    /* a copy: deleted_use may define an implicit member, adding entities
       that may move entity_table's */
    const Entity x = entity_table[c];
    Optional<sema::Class> object_class;
    if (object)
        object_class = class_or_none(implied.type);
    /* [class.access.base]/5: the class a qualified name gives, which the
       object was converted to */
    Optional<sema::Class> named_in;
    bool ambiguous_base = false;
    if (callee_at.index() &&
        is_operator(tokens[callee_at - 1], PreprocessingOpOrPunc::ColonColon))
        named_in = object_class;
    /* [namespace.udecl]/16, [class.member.lookup]: the function chosen may
       be a base class's, found through a using-declaration of the object's
       class; the implicit object argument converts to that base class, which
       is ill-formed when it is an ambiguous base. */
    if (object && x.nonstatic_member && !x.enclosing.is_global() &&
        entity_table[x.enclosing].kind == Entity::Kind::ClassType &&
        object_class && object_class.value().scope() != x.enclosing &&
        entity_table[object_class.value()].kind == Entity::Kind::ClassType) {
        bool ambiguous = false;
        if (entity_table[object_class.value()].details().size &&
            base_step(object_class, x.enclosing.to_class(), ambiguous) &&
            ambiguous)
            return ill_formed(n,
                              "the implicit object argument converts to the "
                              "function's class, an ambiguous base class of "
                              "the object's class",
                              "class.member.lookup");
    }
    /* [class.protected]/1: the object expression's class, as written (the
       implied object argument may be its base subobject) */
    if (object &&
        semantics[f.node].kind == SemanticNode::Kind::BoundMemberFunction &&
        semantics[f.node]
            .as<SemanticNode::Kind::BoundMemberFunction>()
            .accessed_through())
        object_class = class_or_none(
            entity_index_in(semantics[f.node]
                                .as<SemanticNode::Kind::BoundMemberFunction>()
                                .accessed_through()));
    /* [class.access.base]/6: the object converts to the class the function is
       named in, a base accessible here */
    if (x.nonstatic_member && named_in && object_class &&
        object_class != named_in &&
        base_step(object_class, *named_in, ambiguous_base) &&
        !accessible_named_in(*object_class, *named_in, Access::Public, 0))
        return ill_formed(n,
                          "the object cannot be converted to the class the "
                          "member is named in, an inaccessible base class",
                          "class.access.base");
    Optional<sema::Scope> access_class_of;
    if (object_class)
        access_class_of = object_class.value().scope();
    if (!access_class_of)
        access_class_of = scope_of(using_naming_class(callee_at));
    /* [class.access]/4: "access control is applied to the function
       selected by overload resolution" */
    VTRY(allowed, member_access_allowed(
                      n.first_token(), declared_of(c),
                      class_or_none(index_of(access_class_of)), named_in));
    /* [dcl.fct.def.delete]/2: "If a function is overloaded, it is
       referenced only if the function is selected by overload
       resolution." */
    VTRY_SET(r, deleted_use(callee_at, function_of(c)));
    if (use < name_uses.size() && !name_uses[use].entity)
        name_uses[use].entity = declared_or_none(c);
    /* the expression the name is, as analysed: its type and entity are
       the function's chosen */
    const bool bound = callee().kind == SemanticNode::Kind::BoundMemberFunction;
    const SemanticIndex named = f.node;
    f.node = semantics.with(named, [&](SemanticNode &selected) {
        selected.type = x.type;
        if (bound && !x.nonstatic_member)
            selected.category = ValueCategory::Lvalue;
        if (implicit_this && !static_with_object) {
            selected.kind = SemanticNode::Kind::BoundMemberFunction;
            selected.edit<SemanticNode::Kind::BoundMemberFunction>().set_object(
                implicit_this);
            selected.set_entity_b(c);
            selected.edit<SemanticNode::Kind::BoundMemberFunction>()
                .set_accessed_through(0);
        } else if (static_with_object) {
            selected.kind = SemanticNode::Kind::Entity;
            selected.set_entity_a(c);
            selected.clear_b_and_c();

        } else if (bound) {
            selected.set_entity_b(c);
        } else {
            selected.set_entity_a(c);
        }
    });
    if (static_with_object ||
        (!bound && !(implicit_this && !static_with_object)))
        f.entity = declared_or_none(c);
    if (size_t i = latest_expression(named); i < expressions.size()) {
        ExpressionMeaning &meaning = expressions[i].meaning;
        meaning.node = f.node;
        meaning.type = x.type;
        /* [expr.ref]/6.3: a static member function is an lvalue */
        if (bound && !x.nonstatic_member)
            meaning.category = ValueCategory::Lvalue;
        if (!bound && !(implicit_this && !static_with_object))
            meaning.entity = declared_or_none(c);
    }
    f.type = x.type;
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
