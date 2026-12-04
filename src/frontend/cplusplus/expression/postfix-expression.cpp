/*
 * postfix-expression.cpp: [expr.post] Postfix expressions, with the subclauses
 * that give its alternatives their meaning: [expr.sub], [expr.call],
 * [expr.type.conv], [expr.ref], [expr.post.incr], [expr.dynamic.cast],
 * [expr.typeid], [expr.static.cast], [expr.reinterpret.cast],
 * [expr.const.cast].
 *
 *     postfix-expression:
 *         primary-expression
 *         postfix-expression [ expr-or-braced-init-list ]
 *         postfix-expression ( expression-list_opt )
 *         simple-type-specifier ( expression-list_opt )
 *         typename-specifier ( expression-list_opt )
 *         simple-type-specifier braced-init-list
 *         typename-specifier braced-init-list
 *         postfix-expression . template_opt id-expression
 *         postfix-expression -> template_opt id-expression
 *         postfix-expression ++
 *         postfix-expression --
 *         dynamic_cast < type-id > ( expression )
 *         static_cast < type-id > ( expression )
 *         reinterpret_cast < type-id > ( expression )
 *         const_cast < type-id > ( expression )
 *         typeid ( expression )
 *         typeid ( type-id )
 */
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/builtin-registry.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [expr.post]/1: "Postfix expressions group left-to-right": what begins
 * one (a primary-expression, a type with its initializer, a named cast,
 * typeid) is the operand of the first suffix, and each suffix makes the
 * operand of the next.  With no suffix, the primary-expression passes
 * through.
 *
 * [expr.type.conv]/1: "A simple-type-specifier or typename-specifier
 * followed by a parenthesized optional expression-list or by a
 * braced-init-list (the initializer) constructs a value of the specified
 * type given the initializer."  A name begins this alternative when lookup
 * finds a type; otherwise it is a primary-expression.
 *
 * typename-specifier is P7's, as are the template after . and -> and a
 * member's template-id; a placeholder for a deduced type (auto(x),
 * P0849R8, C++23) is not n4861's.
 */
node_index parser::postfix_expression()
{
    /* [temp.names]/3: a > in brackets nested in a template-argument-list
       is an operator */
    flag_set greater(greater_is_operator, true);
    size_t mark = begin_node();
    token_index first = position;
    node_index n = 0;
    standard_keyword k = keyword_of(peek());
    bool type = false;
    switch (k) {
    case standard_keyword::dynamic_cast_:
    case standard_keyword::static_cast_:
    case standard_keyword::reinterpret_cast_:
    case standard_keyword::const_cast_:
        add_token();
        if (!accept(preprocessing_op_or_punc::LESS))
            return expected("'<' after the cast's keyword", "expr.post");
        {
            flag_set closing(greater_is_operator, false);
            /* [temp.res]/5: the type-id of a static_cast ... */
            flag_set only(type_id_only, true);
            type_id();
        }
        if (failed())
            return 0;
        if (!accept_closing_angle())
            return expected("'>' after the type-id", "expr.post");
        if (!accept(preprocessing_op_or_punc::LEFT_PARENTHESIS))
            return expected("'(' before the cast's operand", "expr.post");
        expression();
        if (failed())
            return 0;
        if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
            return expected("')' after the cast's operand", "expr.post");
        n = finish_node(syntax_kind::postfix_expression, mark, first);
        break;
    case standard_keyword::typeid_:
        add_token();
        if (!at(preprocessing_op_or_punc::LEFT_PARENTHESIS))
            return expected("'(' after typeid", "expr.typeid");
        /* typeid ( type-id ) when the operand can be one
           ([dcl.ambig.res]/2) */
        if (!parenthesized_type_id(false)) {
            if (failed())
                return 0;
            add_token();
            expression();
            if (failed())
                return 0;
            if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
                return expected("')' after the operand of typeid",
                                "expr.typeid");
        }
        n = finish_node(syntax_kind::postfix_expression, mark, first);
        break;
    case standard_keyword::typename_:
        /* [expr.type.conv]: typename-specifier ( expression-list_opt ) or
           braced-init-list */
        typename_specifier();
        type = true;
        break;
    case standard_keyword::auto_:
        /* P0849R8 (C++23), [expr.type.conv]: auto ( expression-list_opt )
           and auto braced-init-list, a simple-type-specifier that is the
           placeholder; any other use of auto here is not an expression */
        if (!at(preprocessing_op_or_punc::LEFT_PARENTHESIS, 1) &&
            !at(preprocessing_op_or_punc::LEFT_BRACE, 1))
            return beyond_this_step();
        add_token();
        type = true;
        break;
    case standard_keyword::decltype_:
        /* decltype-specifier :: begins a qualified-id */
        if (!at(preprocessing_op_or_punc::COLON_COLON, group_end(1))) {
            if (at(standard_keyword::auto_, 2))
                return beyond_this_step(); /* decltype(auto)(x): P0849R8 */
            decltype_specifier();
            type = true;
        }
        break;
    default:
        if (is_simple_type_keyword(k)) {
            add_token();
            type = true;
        } else if (at_identifier() ||
                   at(preprocessing_op_or_punc::COLON_COLON)) {
            unsigned length = 0;
            if (classify_name(0, &length, false) == name_class::type &&
                !at(preprocessing_op_or_punc::COLON_COLON, length)) {
                if (at(preprocessing_op_or_punc::LESS, length))
                    return beyond_this_step(); /* a template-id: P7 */
                if (at(preprocessing_op_or_punc::LEFT_PARENTHESIS, length) ||
                    at(preprocessing_op_or_punc::LEFT_BRACE, length)) {
                    simple_type_specifier_with_name();
                    type = true;
                }
            }
        }
        break;
    }
    if (failed())
        return 0;
    if (type) {
        if (at(preprocessing_op_or_punc::LEFT_PARENTHESIS)) {
            if (!parenthesized_expression_list(
                    "')' to close the expression-list", "expr.type.conv"))
                return 0;
        } else if (at(preprocessing_op_or_punc::LEFT_BRACE)) {
            if (list_initialization_missing())
                return 0;
            braced_init_list();
            if (failed())
                return 0;
        } else {
            return expected("'(' or a braced-init-list after the "
                            "simple-type-specifier",
                            "expr.type.conv");
        }
        n = finish_node(syntax_kind::postfix_expression, mark, first);
    } else if (!n) {
        n = primary_expression();
        if (failed())
            return 0;
    }
    return postfix_expression_suffixes(mark, first, n);
}

/* the suffixes after what begins a postfix-expression n, which starts at
   mark and first */
node_index parser::postfix_expression_suffixes(size_t mark, token_index first,
                                               node_index n)
{
    const implementation_defined_behavior &b = tokens.files.behavior;
    for (;;) {
        if (at(preprocessing_op_or_punc::LEFT_BRACKET)) {
            /* [dcl.attr.grammar]/7: "Two consecutive left square bracket
               tokens shall appear only when introducing an
               attribute-specifier": a[[]{ return 0; }()] is ill-formed */
            if (at(preprocessing_op_or_punc::LEFT_BRACKET, 1))
                return misplaced_attribute_brackets();
            add_token();
            if (b.has(language_feature::multidimensional_subscript)) {
                /* P2128R6 (C++23):
                       postfix-expression [ expression-list_opt ] */
                if (!at(preprocessing_op_or_punc::RIGHT_BRACKET))
                    expression_list();
            } else if (at(preprocessing_op_or_punc::LEFT_BRACE)) {
                if (!list_initialization_missing())
                    braced_init_list();
            } else {
                expression();
            }
            if (failed())
                return 0;
            if (!accept(preprocessing_op_or_punc::RIGHT_BRACKET))
                return expected("']' to close the subscript", "expr.sub");
        } else if (at(preprocessing_op_or_punc::LEFT_PARENTHESIS)) {
            if (!parenthesized_expression_list(
                    "')' to close the expression-list", "expr.call"))
                return 0;
        } else if (at(preprocessing_op_or_punc::DOT) ||
                   at(preprocessing_op_or_punc::ARROW)) {
            add_token();
            id_expression(true);
            if (failed())
                return 0;
        } else if (at(preprocessing_op_or_punc::PLUS_PLUS) ||
                   at(preprocessing_op_or_punc::MINUS_MINUS)) {
            add_token();
        } else {
            break;
        }
        n = finish_node(syntax_kind::postfix_expression, mark, first);
    }
    return n;
}

/*
 *     expression-list:
 *         initializer-list
 */
node_index parser::expression_list()
{
    return initializer_list(false);
}

bool parser::parenthesized_expression_list(const char *what,
                                           const char *subclause)
{
    add_token(); /* ( */
    if (!at(preprocessing_op_or_punc::RIGHT_PARENTHESIS)) {
        expression_list();
        if (failed())
            return false;
    }
    if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS)) {
        expected(what, subclause);
        return false;
    }
    return true;
}

/* ---- semantic analysis ---------------------------------------------- */

/*
 * The postfix expressions analysis has rules for: [expr.sub] subscripting,
 * [expr.post.incr] postfix ++ and --, and [expr.type.conv] the functional
 * notation T(e), T() and T{e} of a fundamental type.  A function call
 * ([expr.call]) needs overload resolution and is not analysed yet.
 */
/*
 * The named casts: [expr.static.cast]/1: "The result of the expression
 * static_cast<T>(v) is the result of converting the expression v to type
 * T."; [expr.const.cast]/1: "The result of the expression const_cast<T>(v)
 * is of type T."; [expr.reinterpret.cast]/1: "The result of the expression
 * reinterpret_cast<T>(v) is the result of converting the expression v to
 * type T."  Each the conversions of its own subclause, explicit_conversion
 * (cast-expression.cpp) with that cast alone.  A dynamic_cast that is not a
 * static one calls the run-time library (conversion_kind::dynamic_cast_).
 */
analysis_result semantic_analysis::named_cast(PostfixOperationNamedCast cast,
                                              expression_meaning &m)
{
    SyntaxRef n = cast.node;
    standard_keyword keyword = cast.keyword().keyword();
    CastKinds kinds = CastKind::static_;
    if (keyword == standard_keyword::dynamic_cast_) {
        VTRY_VALUE(to, type_id(cast.type_id()));
        VTRY(er, target_expression(cast.operand(), to, m));
        type_kind written = type_table[to.unqualified()].kind;
        if (written == type_kind::lvalue_reference ||
            written == type_kind::rvalue_reference)
            return dynamic_cast_to_reference(n, to, m);
        if (!is_pointer(to))
            return not_supported_because(
                n, "expr.dynamic.cast", "a dynamic_cast to a non-pointer type");
        if (m.category != value_category::prvalue && is_pointer(m.type)) {
            m.type = qualified_type::make(m.type.unqualified(), cv_none);
            m.category = value_category::prvalue;
            converted(m, conversion_kind::lvalue_to_rvalue);
        }
        if (!is_pointer(m.type))
            return not_supported_because(
                n, "expr.dynamic.cast",
                "a dynamic_cast from a non-pointer type");
        qualified_type to_pt = type_table[to.unqualified()].operand;
        qualified_type from_pt = type_table[m.type.unqualified()].operand;
        /* [expr.dynamic.cast]/1, /7: "pointer to cv void" names the most
           derived object of a polymorphic class */
        bool to_void =
            type_table[to_pt.unqualified()].kind == type_kind::fundamental &&
            type_table[to_pt.unqualified()].fundamental ==
                fundamental_type::void_;
        if ((!to_void &&
             type_table[to_pt.unqualified()].kind != type_kind::class_type) ||
            type_table[from_pt.unqualified()].kind != type_kind::class_type)
            return not_supported_because(
                n, "expr.dynamic.cast",
                "a dynamic_cast with a non-class pointee");
        if (from_pt.cv().without(to_pt.cv()))
            return ill_formed(n, "dynamic_cast cannot cast away qualifiers",
                              "expr.dynamic.cast");
        entity_index src = type_table[from_pt.unqualified()].entity;
        require_complete(src);
        if (!entity_table[src].defined)
            return not_supported_because(
                n, "expr.dynamic.cast",
                "a dynamic_cast involving an incomplete class");
        if (!to_void) {
            entity_index dst = type_table[to_pt.unqualified()].entity;
            require_complete(dst);
            if (!entity_table[dst].defined)
                return not_supported_because(
                    n, "expr.dynamic.cast",
                    "a dynamic_cast involving an incomplete class");
            bool ambiguous = false;
            if (src == dst || base_step(src, dst, ambiguous))
                return explicit_conversion(n, to, m, CastKind::static_);
        }
        if (!polymorphic_class(src))
            return ill_formed(
                n, "the operand of a runtime dynamic_cast shall be polymorphic",
                "expr.dynamic.cast");
        m.type = to;
        m.category = value_category::prvalue;
        m.evaluation = constness::not_constant;
        converted(m, conversion_kind::dynamic_cast_);
        return analysis_result::well_formed;
    }
    if (keyword == standard_keyword::const_cast_)
        kinds = CastKind::const_;
    else if (keyword == standard_keyword::reinterpret_cast_)
        kinds = CastKind::reinterpret;
    else if (keyword != standard_keyword::static_cast_)
        return not_supported_because(n, "expr.dynamic.cast",
                                     "a named cast keyword that has no rules");
    VTRY_VALUE(to, type_id(cast.type_id()));
    /* [over.over]/1: "an explicit type conversion" */
    VTRY(r, target_expression(cast.operand(), to, m));
    return explicit_conversion(n, to, m, kinds);
}

/*
 * [expr.dynamic.cast]/2, /8, /9 for a reference target: "If T is an lvalue
 * reference type, v shall be an lvalue"; the result refers to the object a
 * pointer cast of the operand's address finds, and where it finds none
 * "an exception of a type that would match a handler of type
 * std::bad_cast" is thrown (conversion_kind::dynamic_cast_reference).
 */
analysis_result
semantic_analysis::dynamic_cast_to_reference(SyntaxRef n, qualified_type to,
                                             expression_meaning &m)
{
    const struct type target = type_table[to.unqualified()];
    qualified_type referenced = target.operand;
    value_category result = value_category::xvalue;
    if (target.kind == type_kind::lvalue_reference) {
        result = value_category::lvalue;
        if (m.category != value_category::lvalue)
            return ill_formed(
                n,
                "the operand of a dynamic_cast to an lvalue reference "
                "shall be an lvalue",
                "expr.dynamic.cast");
    } else if (m.category == value_category::prvalue) {
        return not_supported_because(
            n, "expr.dynamic.cast",
            "a dynamic_cast of a prvalue to an rvalue reference");
    }
    if (type_table[referenced.unqualified()].kind != type_kind::class_type ||
        type_table[m.type.unqualified()].kind != type_kind::class_type)
        return not_supported_because(
            n, "expr.dynamic.cast",
            "a dynamic_cast of or to a reference to no class");
    if (m.type.cv().without(referenced.cv()))
        return ill_formed(n, "dynamic_cast cannot cast away qualifiers",
                          "expr.dynamic.cast");
    entity_index src = type_table[m.type.unqualified()].entity;
    entity_index dst = type_table[referenced.unqualified()].entity;
    require_complete(src);
    require_complete(dst);
    if (!entity_table[src].defined || !entity_table[dst].defined)
        return not_supported_because(
            n, "expr.dynamic.cast",
            "a dynamic_cast involving an incomplete class");
    bool ambiguous = false;
    if (src == dst || base_step(src, dst, ambiguous))
        return explicit_conversion(n, to, m, CastKind::static_);
    if (!polymorphic_class(src))
        return ill_formed(
            n, "the operand of a runtime dynamic_cast shall be polymorphic",
            "expr.dynamic.cast");
    token_index at = n.first_token();
    expression_meaning pointer = m;
    pointer.type = qualified_type::make(type_table.pointer_to(m.type), cv_none);
    pointer.category = value_category::prvalue;
    pointer.evaluation = constness::not_constant;
    pointer.node = expression_node(semantic_kind::address, pointer, at, m.node);
    pointer.type =
        qualified_type::make(type_table.pointer_to(referenced), cv_none);
    converted(pointer, conversion_kind::dynamic_cast_reference);
    m.type = referenced;
    m.category = result;
    m.evaluation = constness::not_constant;
    m.node = expression_node(semantic_kind::indirection, m, at, pointer.node);
    return analysis_result::well_formed;
}

/*
 * [expr.typeid]/1: "The result of a typeid expression is an lvalue of
 * static type const std::type_info".  /6: "If the header <typeinfo> is not
 * imported or included prior to a use of typeid, the program is
 * ill-formed."  A type-id operand (/4) and an unevaluated expression
 * operand that is not a glvalue of polymorphic class type (/3) name the
 * static type, which std::type_info object (a variable of the ABI's name,
 * typeid_object) is the glvalue; /2's dynamic type has no rules.  The
 * object's address is a constant; the run-time library defines the objects
 * of the fundamental types, and a class's has no lowering yet.
 */
analysis_result
semantic_analysis::type_identification(PostfixOperationTypeidOperation syntax,
                                       expression_meaning &m)
{
    SyntaxRef n = syntax.node;
    SyntaxElement written = syntax.operand();
    qualified_type operand;
    if (written.is(syntax_kind::type_id)) {
        VTRY(r, type_id(written).into(operand));
    } else {
        expression_meaning e;
        unevaluated++;
        unevaluated_operator++;
        analysis_result r = expression(written, e);
        unevaluated_operator--;
        unevaluated--;
        if (r != analysis_result::well_formed)
            return r;
        operand = e.type;
        if (e.category != value_category::prvalue &&
            type_table[operand.unqualified()].kind == type_kind::class_type &&
            entity_table[type_table[operand.unqualified()].entity]
                .details()
                .dynamic)
            return not_supported_because(
                n, "expr.typeid",
                "typeid of a glvalue of polymorphic class type");
    }
    if (depends_on_template_parameter(operand))
        return not_supported_because(n, "expr.typeid",
                                     "typeid of a dependent type");
    const struct type record = type_table[operand.unqualified()];
    if (record.kind == type_kind::lvalue_reference ||
        record.kind == type_kind::rvalue_reference)
        operand = record.operand;
    const struct type shape = type_table[operand.unqualified()];
    require_complete(shape.entity);
    if (shape.kind == type_kind::class_type &&
        !entity_table[shape.entity].details().size)
        return ill_formed(n, "typeid of an incomplete class", "expr.typeid");
    entity_index std_ =
        entity_table.find(0, tokens.pp.identifier("std", 3) + 1);
    entity_index info = 0;
    if (std_ && is_namespace(std_) && std_namespace(std_)) {
        lookup_result found = lookup_in_namespace(
            std_, tokens.pp.identifier("type_info", 9) + 1, lookup_filter::any);
        if (found.ambiguous)
            return not_supported_because(
                n, "namespace.qual", "an ambiguous lookup of std::type_info");
        info = found.entity;
    }
    /* [expr.typeid]/1: an lvalue of type const std::type_info, which may be
       incomplete here (clang asks only for its declaration; a use of a
       member needs the class complete, [expr.ref]) */
    if (!info || entity_table[info].kind != entity_kind::class_type)
        return ill_formed(n,
                          "the header <typeinfo> shall be included before a "
                          "use of typeid",
                          "expr.typeid");
    /* /5: "the top-level cv-qualifiers of the glvalue ... are ignored" */
    entity_index object = typeid_object(operand, info);
    m = expression_meaning();
    m.type = entity_table[object].type;
    m.category = value_category::lvalue;
    m.entity = object;
    m.evaluation = constness::constant;
    m.node = expression_node(semantic_kind::entity, m, n.first_token(),
                             object.index());
    return analysis_result::well_formed;
}

entity_index semantic_analysis::typeid_object(qualified_type type,
                                              entity_index info)
{
    type_index named = type.unqualified();
    for (entity_index e : typeid_objects)
        if (entity_table[e].details().typeinfo_of == named)
            return e;
    entity_index e = entity_table.make(entity_kind::variable, 0, 0);
    entity_table[e].type =
        qualified_type::make(entity_table[info].type.unqualified(), cv_const);
    entity_table[e].set(&entity_details::typeinfo_of, named);
    entity_table[e].linkage_of_name = linkage::external;
    typeid_objects.append(e);
    return e;
}

analysis_result semantic_analysis::postfix(SyntaxRef n, expression_meaning &m)
{
    PostfixOperation post = n.postfix_operation();
    if (PostfixOperationTypeidOperation id = post.typeid_operation())
        return type_identification(id, m);
    if (PostfixOperationIncrement inc = post.increment())
        return increment(n, inc.operand(),
                         inc.op().is(preprocessing_op_or_punc::MINUS_MINUS),
                         true, m);
    if (n.size() < 2)
        return not_supported_because(n, "expr.post",
                                     "a postfix expression with too few parts");
    if (PostfixOperationNamedCast cast = post.named_cast())
        return named_cast(cast, m);
    if (post.member_access())
        return member_reference(n, m);
    /* [expr.type.conv]/1: "A simple-type-specifier or typename-specifier
       followed by a parenthesized optional expression-list or by a
       braced-init-list (the initializer) constructs a value of the
       specified type given the initializer." */
    InitializerParts written = InitializerParts::after(n, 1);
    bool parenthesized =
        written.form == InitializerParts::syntax_form::parenthesized;
    bool braced = written.form == InitializerParts::syntax_form::braced;
    type_index named = 0;
    /* [dcl.type.simple]/1: nested-name-specifier(opt) type-name */
    entity_index class_named = 0;
    Qualifiers named_cv = cv_none;
    template_ref deduced_ct = 0;
    if ((parenthesized || braced) &&
        n[0].is(syntax_kind::simple_type_specifier) && n[0].size() == 2 &&
        n[0][0].is(syntax_kind::nested_name_specifier) && n[0][1].is_token() &&
        tokens[n[0][1].token()].kind == token_kind::identifier) {
        nominated_scope qscope;
        if (nested_name_specifier(n[0][0], false).into(qscope) ==
                analysis_result::well_formed &&
            !qscope.dependent) {
            entity_index scope = qscope.entity;
            if (qscope.global)
                scope = 0;
            lookup_result qf = lookup_qualified(
                scope, tokens.identifier(n[0][1].token()), lookup_filter::any);
            if (!qf.entity && !qf.ambiguous)
                deduced_ct = class_template_for_deduction(qf.unknown_entity);
        }
    }
    if ((parenthesized || braced) && !deduced_ct &&
        n[0].is(syntax_kind::simple_type_specifier)) {
        VTRY(r, qualified_type_name(n[0], named, named_cv));
        if (type_table[named].kind == type_kind::class_type &&
            entity_table[type_table[named].entity].kind ==
                entity_kind::class_type)
            class_named = type_table[named].entity;
    }
    if ((parenthesized || braced) && n[0].is(syntax_kind::typename_specifier)) {
        /* [temp.res]/3 with [expr.type.conv]/1: typename Q::name(args), the
           type the typename-specifier denotes */
        VTRY(r, typename_type(n[0], named, named_cv));
        if (type_table[named].kind == type_kind::class_type &&
            entity_table[type_table[named].entity].kind ==
                entity_kind::class_type)
            class_named = type_table[named].entity;
    }
    if ((parenthesized || braced) && n[0].is(syntax_kind::decltype_specifier)) {
        /* [dcl.type.simple]/1 with [expr.type.conv]/1: a decltype-specifier
           is a simple-type-specifier, decltype(e)(args) of the type it
           denotes ([dcl.type.decltype]/1) */
        qualified_type denoted;
        VTRY(r, decltype_type(n[0], denoted));
        named = denoted.unqualified();
        named_cv = denoted.cv();
        if (type_table[named].kind == type_kind::class_type &&
            entity_table[type_table[named].entity].kind ==
                entity_kind::class_type)
            class_named = type_table[named].entity;
    }
    /* [expr.prim.id.qual] with [expr.type.conv]/1: Q::name(args) the parser
       kept as a qualified-id (a member of a specialization it does not
       instantiate) whose name lookup finds a type.  In an instantiation
       such a name may have been dependent, and needs typename
       ([temp.res]/10): class_member_value reports it */
    if ((parenthesized || braced) && !instantiation_depth &&
        n[0].is(syntax_kind::qualified_id) && n[0].size() == 2 &&
        n[0][0].is(syntax_kind::nested_name_specifier) && n[0][1].is_token() &&
        tokens[n[0][1].token()].kind == token_kind::identifier) {
        nominated_scope qscope;
        if (nested_name_specifier(n[0][0], false).into(qscope) ==
                analysis_result::well_formed &&
            !qscope.dependent) {
            entity_index scope = qscope.entity;
            if (qscope.global)
                scope = 0;
            token_index at = n[0][1].token();
            lookup_result found = lookup_qualified(scope, tokens.identifier(at),
                                                   lookup_filter::any);
            entity_index e = found.entity;
            if (found.ambiguous || found.unknown)
                e = 0;
            bool type = false;
            if (e) {
                entity_kind kind = entity_table[e].kind;
                type = kind == entity_kind::class_type ||
                       kind == entity_kind::typedef_name ||
                       kind == entity_kind::enumeration;
            }
            if (type) {
                if (!accessible(e))
                    return ill_formed_at_token(at,
                                               "a private or protected "
                                               "member's name can be used only "
                                               "by members and friends of the "
                                               "class in which it is declared",
                                               "class.access");
                used(at, e);
                if (entity_table[e].kind == entity_kind::class_type) {
                    class_named = e;
                } else {
                    named = entity_table[e].type.unqualified();
                    named_cv = entity_table[e].type.cv();
                    if (type_table[named].kind == type_kind::class_type &&
                        entity_table[type_table[named].entity].kind ==
                            entity_kind::class_type)
                        class_named = type_table[named].entity;
                }
            }
        }
    }
    if ((parenthesized || braced) && n[0].is_token()) {
        const token &t = tokens[n[0].token()];
        if (t.kind == token_kind::identifier) {
            entity_index e = lookup(tokens.identifier(n[0].token()));
            if (e && entity_table[e].kind == entity_kind::class_type) {
                class_named = e;
                used(n[0].token(), e);
            } else if (e &&
                       (entity_table[e].kind == entity_kind::typedef_name ||
                        entity_table[e].kind == entity_kind::enumeration)) {
                named = entity_table[e].type.unqualified();
                named_cv = entity_table[e].type.cv();
                used(n[0].token(), e);
            }
        } else if (t.kind == token_kind::keyword) {
            simple_type_keywords k;
            switch (syntax_parser.keyword_of(t)) {
            case standard_keyword::signed_:
                k.signed_ = 1;
                break;
            case standard_keyword::unsigned_:
                k.unsigned_ = 1;
                break;
            case standard_keyword::short_:
                k.short_ = 1;
                break;
            case standard_keyword::long_:
                k.long_ = 1;
                break;
            case standard_keyword::char_:
                k.char_ = 1;
                break;
            case standard_keyword::int_:
                k.int_ = 1;
                break;
            case standard_keyword::double_:
                k.double_ = 1;
                break;
            case standard_keyword::bool_:
                k.alone = 1;
                k.alone_type = fundamental_type::bool_;
                break;
            case standard_keyword::float_:
                k.alone = 1;
                k.alone_type = fundamental_type::float_;
                break;
            case standard_keyword::void_:
                k.alone = 1;
                k.alone_type = fundamental_type::void_;
                break;
            case standard_keyword::wchar_t_:
                k.alone = 1;
                k.alone_type = fundamental_type::wchar_t_;
                break;
            case standard_keyword::char8_t_:
                k.alone = 1;
                k.alone_type = fundamental_type::char8_t_;
                break;
            case standard_keyword::char16_t_:
                k.alone = 1;
                k.alone_type = fundamental_type::char16_t_;
                break;
            case standard_keyword::char32_t_:
                k.alone = 1;
                k.alone_type = fundamental_type::char32_t_;
                break;
            case standard_keyword::auto_: {
                /* [expr.type.conv]/1 (C++23): auto(x) and auto{x} name the
                   type deduced for "auto t(x)" ([dcl.type.auto.deduct]/2),
                   that is, x's type decayed ([temp.deduct.call]/2): a
                   prvalue copy of x ([expr.type.conv]/2) */
                if (tokens.files.behavior.edition <
                    standard_edition::cplusplus_23)
                    return ill_formed(n,
                                      "'auto' as a functional-style cast is a "
                                      "C++23 extension",
                                      "expr.type.conv");
                SyntaxElement only = written.list;
                if (braced && written.clause.size() == 3 &&
                    !written.clause[1].is(syntax_kind::initializer_list,
                                          syntax_kind::braced_init_list))
                    only = written.clause[1];
                if (!only || (parenthesized && written.list_of_several()) ||
                    has_pack_expansion(only))
                    return ill_formed(
                        n, "auto(...) with other than one expression",
                        "expr.type.conv");
                expression_meaning argument;
                VTRY(r, expression(only, argument));
                VTRY_SET(r, operand_value(n, argument));
                qualified_type deduced = decayed(argument.type);
                named = deduced.unqualified();
                named_cv = deduced.cv();
                if (type_table[named].kind == type_kind::class_type &&
                    entity_table[type_table[named].entity].kind ==
                        entity_kind::class_type)
                    class_named = type_table[named].entity;
                break;
            }
            default:
                return not_supported_because(
                    n, "expr.type.conv",
                    "a type conversion with an unhandled type keyword");
            }
            if (syntax_parser.keyword_of(t) != standard_keyword::auto_) {
                VTRY(r, simple_type(n, k, named));
            }
        }
    }
    if ((parenthesized || braced) &&
        (deduced_ct || (n[0].is_token() &&
                        tokens[n[0].token()].kind == token_kind::identifier &&
                        !class_named && !named))) {
        /* [dcl.type.class.deduct]/1: a template-name of a class template
           alone is a placeholder for a deduced class type, which
           [expr.type.conv]/1 allows as the simple-type-specifier */
        template_ref ct = deduced_ct;
        if (!ct) {
            lookup_result x = lookup_unqualified(
                tokens.identifier(n[0].token()), lookup_filter::any);
            ct = class_template_for_deduction(x.unknown_entity);
        }
        if (ct && n.size() <= 4) {
            entity_index deduced = 0;
            /* a lambda-expression among the arguments is one closure for
               the deduction and the initialization */
            deduction_closures closures(*this);
            closures.keep(n.index());
            analysis_result r = deduced_class(n, ct, deduced);
            if (r == analysis_result::well_formed)
                r = class_conversion(n, deduced, m);
            return r;
        }
    }
    if (named_cv.without(cv_const))
        return not_supported_because(
            n, "expr.type.conv",
            "a volatile type specifier in an explicit type conversion");
    if (named_cv) {
        /* [expr.type]/2: a prvalue that is no class or array loses the
           cv-qualifiers (below); a const class's prvalue keeps them */
        entity_index const_class = class_named;
        if (!const_class && named &&
            type_table[named].kind == type_kind::class_type &&
            entity_table[type_table[named].entity].kind ==
                entity_kind::class_type)
            const_class = type_table[named].entity;
        if (const_class) {
            VTRY(r, class_conversion(n, const_class, m));
            if (m.category == value_category::prvalue)
                m.type = qualified_type::make(m.type.unqualified(), named_cv);
            return r;
        }
    }
    if (class_named)
        return class_conversion(n, class_named, m);
    if ((parenthesized || braced) && n[0].is(syntax_kind::simple_template_id)) {
        /* [temp.names]/1 with [expr.type.conv]/1: a simple-template-id
           naming a class template is a simple-type-specifier
           ([dcl.type.simple]/1), the specialization's class */
        auto id = n[0];
        if (n[0].size() >= 3 && id[0].is_token() && id[0].is_identifier()) {
            lookup_result x = lookup_unqualified(
                tokens.identifier(id[0].token()), lookup_filter::any);
            entity_index found = x.entity;
            if (!found)
                found = x.unknown_entity;
            if (class_template_of(found)) {
                type_index t = 0;
                VTRY(r, template_type(n[0], 0, false, t));
                if (type_table[t].kind != type_kind::class_type)
                    return not_supported_because(
                        n, "temp.res",
                        "an explicit conversion to a template-id that names no "
                        "class");
                return class_conversion(n, type_table[t].entity, m);
            }
            /* [ext:clang_builtin_templates] clang's predeclared templates
               name types too, with no declaration lookup finds */
            uint32_t spelled = tokens.identifier(id[0].token());
            bool builtin = !found && !x.ambiguous &&
                           (is_builtin_make_integer_seq(spelled) ||
                            is_builtin_type_pack_element(spelled) ||
                            is_builtin_common_type(spelled));
            if (builtin || alias_template_of(found)) {
                /* [temp.alias]/2: the alias template-id "is equivalent to
                   the substitution of its template-arguments" in its
                   type: the simple-type-specifier names that type */
                type_index t = 0;
                Qualifiers cv = cv_none;
                VTRY(r, template_type(n[0], 0, false, t, cv));
                if (cv)
                    return not_supported_because(n, "expr.type.conv",
                                                 "an explicit conversion to a "
                                                 "cv-qualified specialization");
                if (type_table[t].kind == type_kind::class_type &&
                    entity_table[type_table[t].entity].kind ==
                        entity_kind::class_type)
                    return class_conversion(n, type_table[t].entity, m);
                named = t;
            }
        }
    }
    if (named) {
        qualified_type to = qualified_type::make(named, cv_none);
        const struct type record = type_table[named];
        if (record.kind == type_kind::class_type &&
            entity_table[record.entity].kind == entity_kind::class_type)
            /* a typedef-name of a class */
            return class_conversion(n, record.entity, m);
        /* [expr.type.conv]/2: with a parenthesized single expression, the
           cast expression, whatever the type: a reference or a pointer to
           member too */
        bool single = parenthesized && written.list &&
                      !written.list_of_several() &&
                      !has_pack_expansion(written.list);
        bool as_cast = single && (record.kind == type_kind::lvalue_reference ||
                                  record.kind == type_kind::rvalue_reference ||
                                  record.kind == type_kind::pointer_to_member);
        /* [ext:gnu_vector_size] a vector type too, with a braced list or a
           single expression */
        bool vector_value = is_vector_kind(record.kind) && (braced || single);
        /* [ext:clang_ext_vector_type] [ext:gnu_vector_size] V() of a
           vector: zero in every element */
        bool zero_vector =
            is_vector_kind(record.kind) && parenthesized && !written.list;
        /* an array typedef-name with a braced list: a prvalue array
           ([dcl.init.list]/3.9 gives it its bound) */
        bool array_value = braced && record.kind == type_kind::array;
        if (!as_cast && !vector_value && !zero_vector && !array_value &&
            record.kind != type_kind::fundamental &&
            record.kind != type_kind::pointer &&
            record.kind != type_kind::pointer_to_member &&
            record.kind != type_kind::enumeration)
            return not_supported_because(
                n, "expr.type.conv",
                "an explicit type conversion to a type that has no rules");
        bool is_void = record.kind == type_kind::fundamental &&
                       record.fundamental == fundamental_type::void_;
        if (zero_vector) {
            m = expression_meaning();
            m.type =
                qualified_type::make(record.operand.unqualified(), cv_none);
            m.evaluation = constness::constant;
            m.value = 0;
            m.node =
                expression_node(semantic_kind::constant, m, n.first_token());
            return vector_splat(n, m, to);
        }
        if (parenthesized && !written.list) {
            /* [expr.type.conv]/2: "Otherwise, if the type is cv void and the
               initializer is () or {}, the expression is a prvalue of the
               specified type that performs no initialization.  Otherwise,
               the expression is a prvalue of the specified type whose result
               object is direct-initialized with the initializer."  T() of a
               scalar: value-initialized ([dcl.init]/11), zero; void(): a
               constant of type void, which has no value */
            m = expression_meaning();
            m.type = to;
            m.evaluation = constness::constant;
            m.value = 0;
            m.node =
                expression_node(semantic_kind::constant, m, n.first_token());
            return analysis_result::well_formed;
        }
        if (parenthesized) {
            if (written.list_of_several()) {
                if (has_pack_expansion(written.list)) {
                    owned_array<expression_meaning> expanded;
                    VTRY(r, expression_list_meanings(written.list, expanded));
                    if (expanded.empty()) {
                        m = expression_meaning();
                        m.type = to;
                        m.evaluation = constness::constant;
                        m.value = 0;
                        m.node = expression_node(semantic_kind::constant, m,
                                                 n.first_token());
                        return analysis_result::well_formed;
                    }
                    if (expanded.size() == 1) {
                        m = expanded[0];
                        return explicit_conversion(n, to, m);
                    }
                }
                /* [dcl.init]/14: "If the entity being initialized does not
                   have class type, the expression-list in a parenthesized
                   initializer shall be a single expression." */
                return ill_formed(n,
                                  "if the entity being initialized does not "
                                  "have class type, the expression-list in a "
                                  "parenthesized initializer shall be a "
                                  "single expression",
                                  "dcl.init");
            }
            /* "If the initializer is a parenthesized single expression, the
               type conversion expression is equivalent to the corresponding
               cast expression." ([over.over]/1: "an explicit type
               conversion" is a target: LLVM's DerefFnTy(handler_helper)) */
            VTRY(r, target_expression(written.list, to, m));
            return explicit_conversion(n, to, m);
        }
        if (braced) {
            if (is_void)
                return not_supported_because(n, "expr.type.conv",
                                             "a braced conversion to void");
            initialized_value result;
            VTRY(r, list_initialization(written.clause, to, true, result));
            m = expression_meaning();
            m.type = to;
            if (array_value)
                m.category = value_category::prvalue;
            m.evaluation = result.evaluation;
            m.value = result.value;
            m.node = result.node;
            /* [dcl.init.list]/3.11: T{} of a scalar is value-initialized,
               a constant like T()'s (a zero node initializes an object, and
               is no operand) */
            if (m.node && semantics[m.node].kind == semantic_kind::zero &&
                m.evaluation == constness::constant &&
                (record.kind == type_kind::fundamental ||
                 record.kind == type_kind::enumeration ||
                 record.kind == type_kind::pointer))
                m.node = expression_node(semantic_kind::constant, m,
                                         n.first_token());
            return analysis_result::well_formed;
        }
        return not_supported_because(
            n, "expr.type.conv",
            "an explicit type conversion with an unhandled form of arguments");
    }
    if (parenthesized)
        return call(n, m);
    if (PostfixOperationSubscript sub = post.subscript()) {
        /* [expr.sub]/1: "One of the expressions shall be a glvalue of type
           "array of T" or a prvalue of type "pointer to T" and the other
           shall be a prvalue of unscoped enumeration or integral type.  The
           result is of type "T". ... The expression E1[E2] is identical (by
           definition) to *((E1)+(E2)), except that in the case of an array
           operand, the result is an lvalue if that operand is an lvalue and
           an xvalue otherwise." */
        if (!sub.index() || sub.index().is(syntax_kind::initializer_list))
            return not_supported_because(
                n, "expr.sub", "a subscript without a single expression");
        expression_meaning a, i;
        analysis_result r = expression(sub.operand(), a);
        bool listed = sub.index().is(syntax_kind::braced_init_list);
        if (r == analysis_result::well_formed && !listed)
            VTRY_SET(r, expression(sub.index(), i));
        /* [over.sub]/1: "the operator function is selected by overload
           resolution ([over.match.oper])" */
        bool handled = false;
        if (r == analysis_result::well_formed)
            r = binary_operator_function(n, sub.bracket().token(),
                                         preprocessing_op_or_punc::LEFT_BRACKET,
                                         sub.operand(), a, sub.index(), i,
                                         handled, m);
        if (r != analysis_result::well_formed || handled)
            return r;
        /* [over.match.oper]/2, [expr.sub]/1: a braced-init-list is the
           argument of an operator function only */
        if (listed)
            return not_supported_because(
                n, "expr.sub",
                "a braced-init-list subscript with no handled operator "
                "function");
        expression_meaning *base = &a, *index = &i;
        auto is_vector = [&](const expression_meaning &x) {
            return is_vector_kind(type_table[x.type.unqualified()].kind);
        };
        if (is_vector(a) || is_vector(i)) {
            /* [ext:gnu_vector_size] v[i]: lane i of the vector, an lvalue
               where the vector is one (clang: of the vector's cv) */
            if (!is_vector(a)) {
                base = &i;
                index = &a;
            }
            bool object = base->category == value_category::lvalue;
            /* clang: a lane of a vector rvalue is an xvalue
               (expression_meaning::xvalue_lane) */
            Qualifiers rvalue_cv = cv_none;
            if (base->category == value_category::xvalue)
                rvalue_cv = base->type.cv();
            if (!object)
                VTRY_SET(r, operand_value(n, *base));
            VTRY_SET(r, operand_value(n, *index));
            promote_enumeration(*index);
            if (!is_integral(index->type))
                return not_supported_because(
                    n, "ext.gnu",
                    "a vector or array subscript that is not of integral type");
            qualified_type lane = type_table[base->type.unqualified()].operand;
            lane = qualified_type::make(lane.unqualified(), base->type.cv());
            constness evaluation = constness::unknown;
            m = expression_meaning();
            m.type = lane;
            m.category = value_category::prvalue;
            if (object)
                m.category = value_category::lvalue;
            m.xvalue_lane = !object;
            m.xvalue_lane_cv = rvalue_cv;
            m.evaluation = evaluation;
            m.beyond_integral_constant = true;
            m.node = expression_node(semantic_kind::subscript, m,
                                     n.first_token(), base->node, index->node);
            return analysis_result::well_formed;
        }
        auto is_array = [&](const expression_meaning &x) {
            return type_table[x.type.unqualified()].kind == type_kind::array;
        };
        if (!is_array(a) && !is_pointer(a.type) &&
            (is_array(i) || is_pointer(i.type))) {
            base = &i;
            index = &a;
        }
        if (is_array(*base) && base->category == value_category::prvalue)
            return not_supported_because(n, "expr.sub",
                                         "a subscript of an array prvalue");
        /* "the result is an lvalue if that operand is an lvalue and an
           xvalue otherwise" */
        bool array_xvalue =
            is_array(*base) && base->category == value_category::xvalue;
        r = operand_value(n, *base);
        if (r == analysis_result::well_formed)
            VTRY_SET(r, operand_value(n, *index));
        /* [expr.sub]/1: "The other shall be a prvalue of unscoped
           enumeration or integral type" */
        promote_enumeration(*index);
        if (!is_pointer(base->type) || !is_integral(index->type)) {
            if ((fundamental_of(base->type) == fundamental_type::none &&
                 !is_pointer(base->type)) ||
                (fundamental_of(index->type) == fundamental_type::none &&
                 !is_pointer(index->type)))
                return not_supported_because(
                    n, "expr.sub",
                    "a subscript with operands of unhandled types");
            return ill_formed(n,
                              "one of the expressions shall be a glvalue of "
                              "type array of T or a prvalue of type pointer "
                              "to T and the other shall be a prvalue of "
                              "unscoped enumeration or integral type",
                              "expr.sub");
        }
        qualified_type element = type_table[base->type.unqualified()].operand;
        if (!is_object_pointer(base->type) || !size_of_type(element))
            return not_supported_because(
                n, "expr.sub",
                "a subscript of a pointer without a sized object type");
        constness evaluation =
            combined_constness(base->evaluation, index->evaluation);
        m = expression_meaning();
        m.type = element;
        m.category = value_category::lvalue;
        if (array_xvalue)
            m.category = value_category::xvalue;
        m.evaluation = evaluation;
        if (m.evaluation == constness::constant)
            m.evaluation = constness::unknown;
        m.node = expression_node(semantic_kind::subscript, m, n.first_token(),
                                 base->node, index->node);
        return analysis_result::well_formed;
    }
    return not_supported_because(n, "expr.post",
                                 "a postfix expression of an unhandled form");
}

/*
 * Whether no guide of the class template with one parameter is as
 * specialized as the copy deduction candidate ([temp.func.order]) for a
 * specialization of the template: a guide of one is a forwarding
 * reference, a template parameter or a const reference to one, a pointer or
 * a reference to an array.  A constructor's guide that names the template
 * itself is not told, but for a constructor template whose own parameter
 * stands for the class's first, which has no default.
 */
bool semantic_analysis::copy_candidate_wins(template_ref ct,
                                            entity_index argument_class)
{
    entity_index primary = function_templates[ct].entity;
    template_parameter_parts form;
    if (!function_templates[ct].parameter_count ||
        !template_parameter_form(
            template_parameter_nodes[function_templates[ct].first_parameter],
            form) ||
        form.has_default)
        return false;
    for (const function_template &g : function_templates) {
        if (g.guide_of != ct)
            continue;
        const struct type &f =
            type_table[entity_table[g.entity].type.unqualified()];
        if (f.kind != type_kind::function || f.parameter_count != 1)
            continue;
        qualified_type p =
            type_table.parameters(entity_table[g.entity].type.unqualified())[0];
        const struct type *k = &type_table[p.unqualified()];
        /* a pack of one (tuple(T...) given one argument) is its element */
        if (k->kind == type_kind::pack_expansion) {
            p = k->operand;
            k = &type_table[p.unqualified()];
        }
        bool lvalue = k->kind == type_kind::lvalue_reference;
        bool reference = lvalue || k->kind == type_kind::rvalue_reference;
        if (reference) {
            p = k->operand;
            k = &type_table[p.unqualified()];
        }
        if (g.implicit_guide) {
            if (k->kind == type_kind::dependent) {
                uint32_t i = entity_table[k->entity].instantiation.number();
                if (!i || instantiations[instantiation_ref::from_number(i)]
                                  .template_entity != primary)
                    continue;
                /* a constructor template naming the template with another
                   parameter than the class's first leaves that one
                   undeduced ([temp.deduct.type]): not viable */
                const instantiation_record &spec =
                    instantiations[instantiation_ref::from_number(i)];
                uint32_t own = function_templates[ct].parameter_count;
                bool undeduced = false;
                for (uint32_t j = own;
                     spec.argument_count && j < g.parameter_count; j++)
                    if (entity_table
                            [template_parameter_entities[g.first_parameter + j]]
                                .type ==
                        template_arguments[spec.first_argument].type)
                        undeduced = true;
                if (!undeduced)
                    return false;
            }
            continue;
        }
        if (k->kind == type_kind::pointer || k->kind == type_kind::array)
            continue;
        /* a guide whose parameter is a specialization of another class
           template cannot take an object that is not one (or derived from
           one): no candidate beside the copy candidate */
        if (k->kind == type_kind::dependent && k->entity) {
            uint32_t i = entity_table[k->entity].instantiation.number();
            if (i) {
                entity_index other =
                    instantiations[instantiation_ref::from_number(i)]
                        .template_entity;
                /* (the argument's class and its bases, by a worklist) */
                bool among = false;
                owned_array<entity_index> work;
                work.append(argument_class);
                while (!work.empty() && !among) {
                    entity_index w = work.back();
                    work.resize(work.size() - 1);
                    const entity &wc = entity_table[w];
                    if (wc.instantiation &&
                        instantiations[wc.instantiation].template_entity ==
                            other)
                        among = true;
                    for (entity_index base : bases_of(wc))
                        work.append(base);
                }
                if (other != primary && !among)
                    continue;
            }
        }
        /* (T & as T, const T &: the copy candidate's by-value parameter
           is the more specialized, [temp.func.order], whatever the
           argument's constness) */
        if (k->kind != type_kind::template_parameter)
            return false;
    }
    return true;
}

/* whether the class template's one parameter is a pack, its only base
   clause that pack expanded, `: Ts...`, and it declares no data member: an
   overload set of closures */
bool semantic_analysis::pack_base_aggregate(const function_template &record,
                                            ClassSpecifier specifier) const
{
    if (record.parameter_count != 1)
        return false;
    uint32_t name =
        entity_table[template_parameter_entities[record.first_parameter]].name;
    SyntaxElement bases = specifier.class_head().base_clause();
    /* the tokens: an access-specifier or none, between : and Ts ... */
    token_index first = bases.first_token(), end = bases.end_token();
    if (end - first < 3 || tokens[end - 2].kind != token_kind::identifier ||
        tokens.identifier(end - 2) != name ||
        tokens[end - 1].op_or_punc != preprocessing_op_or_punc::ELLIPSIS)
        return false;
    for (token_index t = first + 1; t < end - 2; t++)
        if (tokens[t].kind != token_kind::keyword)
            return false;
    for (SyntaxElement member : specifier.member_specification().elements())
        if (member.is(syntax_kind::member_declaration,
                      syntax_kind::simple_declaration)) {
            uint32_t at = leading_gnu_attributes(member.index());
            if (at + 1 < member.size() &&
                member[at].is(syntax_kind::decl_specifier_seq) &&
                !DeclaratorParts(member[at + 1]).parameters())
                return false;
        }
    return true;
}

/*
 * [over.match.class.deduct]/1 (P1816, C++20): the aggregate deduction
 * candidate of a class template with no constructors, for a braced list of
 * elements: its bases, then its members.  Here the simple form only: an
 * unconstrained template, a braced element for each base and each element
 * after them for a member whose type is a type parameter itself
 * (Filler{{dataset}, &S::member}), so that no brace elision takes part.
 * false when the aggregate is of another form.
 */
bool semantic_analysis::aggregate_deduction(
    template_ref ct, const owned_array<expression_meaning> &arguments,
    const owned_array<bool> &braced, owned_array<template_argument> &values,
    owned_array<bool> &set)
{
    const function_template record = function_templates[ct];
    if (!record.definition ||
        !record.definition.is(syntax_kind::class_specifier) ||
        !tokens.files.behavior.has(language_feature::designated_initializers) ||
        template_head_constrained(record.declaration))
        return false;
    for (uint32_t i = 0; i < record.parameter_count; i++) {
        values.append(template_argument());
        set.append(false);
    }
    auto parameter_named = [&](token_index t) {
        uint32_t found = UINT32_MAX;
        if (tokens[t].kind != token_kind::identifier)
            return found;
        for (uint32_t i = 0; i < record.parameter_count; i++)
            if (entity_table
                    [template_parameter_entities[record.first_parameter + i]]
                        .name == tokens.identifier(t))
                found = i;
        return found;
    };
    size_t element = 0;
    auto specifier = record.definition.class_specifier();
    SyntaxElement bases = specifier.class_head().base_clause();
    if (bases && pack_base_aggregate(record, specifier)) {
        /* [over.match.class.deduct]/1: the elements of a pack of base
           classes that ends the aggregate's elements take the remaining
           initializers' types */
        owned_array<template_argument> types;
        for (size_t i = 0; i < arguments.size(); i++) {
            if (braced[i])
                return false;
            template_argument a;
            a.kind = template_argument::kind_t::type;
            a.type =
                qualified_type::make(arguments[i].type.unqualified(), cv_none);
            types.append(a);
        }
        values[0] = make_pack({types.data(), types.size()});
        set[0] = true;
        return true;
    }
    if (bases) {
        for (token_index t = bases.first_token(); t < bases.end_token(); t++)
            if (parameter_named(t) != UINT32_MAX)
                return false;
        for (SyntaxElement x : bases.elements()) {
            if (x.is(syntax_kind::base_specifier_list))
                for (SyntaxElement b : x.elements())
                    element +=
                        !b.is_token() || !b.is(preprocessing_op_or_punc::COMMA);
            else if (!x.is(preprocessing_op_or_punc::COLON))
                element++;
        }
    }
    for (size_t i = 0; i < element && i < braced.size(); i++)
        if (!braced[i])
            return false;
    for (SyntaxElement member : specifier.member_specification().elements()) {
        if (element >= arguments.size())
            break;
        if (!member.is(syntax_kind::member_declaration,
                       syntax_kind::simple_declaration))
            continue;
        uint32_t at = leading_gnu_attributes(member.index());
        if (at + 1 >= member.size() ||
            !member[at].is(syntax_kind::decl_specifier_seq))
            continue;
        DeclaratorParts d(member[at + 1]);
        if (!d.direct || !d.id.is_identifier() || d.parameters())
            continue;
        SyntaxElement type = member[at];
        uint32_t parameter = UINT32_MAX;
        bool dependent = false;
        for (token_index t = type.first_token(); t < type.end_token(); t++)
            if (parameter_named(t) != UINT32_MAX) {
                parameter = parameter_named(t);
                dependent = true;
            }
        if (!dependent || type.end_token() != type.first_token() + 1 ||
            !member[at + 1].is_identifier() || braced[element])
            return false;
        {
            template_argument a;
            a.kind = template_argument::kind_t::type;
            a.type = qualified_type::make(arguments[element].type.unqualified(),
                                          cv_none);
            if (set[parameter] && !(values[parameter] == a))
                return false;
            values[parameter] = a;
            set[parameter] = true;
        }
        element++;
    }
    return element >= arguments.size();
}

/*
 * [over.match.class.deduct]/1: "When resolving a placeholder for a deduced
 * class type ([dcl.type.simple]) where the template-name names a primary
 * class template C, a set of functions and function templates, called the
 * guides of C, is formed", /3: "Initialization and overload resolution are
 * performed as described in [dcl.init] and [over.match.ctor],
 * [over.match.copy], or [over.match.list] ... If overload resolution
 * fails, the program is ill-formed.  Otherwise, the return type of the
 * selected function template specialization becomes the deduced class
 * template specialization."  Of the guides, only the deduction-guides
 * ([over.match.class.deduct]/1.3) are candidates, as function templates
 * ([temp.deduct.guide]); the implicit guides of C's constructors (/1.1) and
 * the copy deduction candidate (/1.2) are not, and a class template whose
 * deduction-guides none is viable for the arguments is not analysed.  The
 * arguments are the initializer's expression-list or braced elements
 * (no braced-init-list element, no pack expansion).
 */
analysis_result semantic_analysis::deduced_class(SyntaxRef n, template_ref ct,
                                                 entity_index &c,
                                                 SyntaxElement lone_argument)
{
    c = 0;
    bool through_alias = deduction_through_alias;
    deduction_through_alias = false;
    owned_array<SyntaxElement> clauses;
    /* (a braced list's pack expansions) */
    owned_array<uint32_t> packs;
    /* a declarator's initializer, or a functional cast's T ( ... ) or
       T { ... } */
    InitializerParts parts(n);
    if (!parts && !lone_argument)
        parts = InitializerParts::after(n, 1);
    if (lone_argument) {
        /* [temp.arg.nontype]/1: a template argument for a parameter of a
           deduced class type, deduced as C x = e; is ([dcl.type.class.deduct]/1) */
        clauses.append(lone_argument);
    } else if (SyntaxElement list = parts.braced_list()) {
        VTRY(gathered, list_clauses(list, clauses, packs));
    } else if (parts.form == InitializerParts::syntax_form::equals) {
        /* [dcl.type.class.deduct]/1: C x = e; the guides are resolved
           for the argument e ([over.match.class.deduct]/3) */
        clauses.append(parts.clause);
    } else if (parts.form == InitializerParts::syntax_form::parenthesized &&
               parts.list) {
        for (SyntaxElement a : parts.list.items(syntax_kind::initializer_list))
            clauses.append(a);
    }
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    owned_array<expression_meaning> arguments;
    owned_array<bool> braced;
    bool any_braced = false;
    for (size_t i = 0; i < clauses.size(); i++) {
        SyntaxElement a = clauses[i];
        if (a.is(preprocessing_op_or_punc::ELLIPSIS))
            return not_supported_because(n, "over.match.class.deduct",
                                         "class template argument deduction "
                                         "from a pack");
        expression_meaning e;
        if (i < packs.size() && packs[i] != no_expansion) {
            /* [temp.variadic]/5: a pack expansion's element, one of
               list_clauses' */
            if (a.is(syntax_kind::braced_init_list))
                return not_supported_because(
                    n, "over.match.class.deduct",
                    "class template argument deduction from a pack of "
                    "braced-init-lists");
            VTRY(one, expansion_expression(a, packs[i], e));
            braced.append(false);
            arguments.append(e);
            continue;
        }
        braced.append(a.is(syntax_kind::braced_init_list));
        if (a.is(syntax_kind::braced_init_list)) {
            /* [temp.deduct.type]/5.6: a braced-init-list deduces nothing
               for a parameter that is no initializer_list or array; one
               that is leaves its template parameter undeduced here */
            any_braced = true;
            /* ([temp.deduct.call]/1: for P'[N] or std::initializer_list<P'>
               the elements give P' and N: the list's elements, when they
               are known) */
            expression_meaning list_argument;
            if (braced_deduction_elements(a, list_argument) ==
                    analysis_result::well_formed &&
                list_argument.braced_known)
                e = list_argument;
            arguments.append(e);
            continue;
        }
        VTRY(r, passed_expression(a, e));
        if (e.entity && entity_table[e.entity].kind == entity_kind::function)
            return not_supported_because(
                n, "over.match.class.deduct",
                "class template argument deduction from a function argument");
        arguments.append(e);
    }
    implicit_deduction_guides(ct);
    entity_index own_specialization{};
    /* [over.match.class.deduct]/1.2, [over.match.best]: a lone argument of
       the template's own specialization selects the copy deduction
       candidate, which deduces its class, unless a guide could be as
       specialized */
    if (arguments.size() == 1) {
        const struct type &argument =
            type_table[arguments[0].type.unqualified()];
        if (argument.kind == type_kind::class_type &&
            class_template_of(argument.entity) == ct) {
            /* only a function parameter: another argument may be a
               template's, whose explicit instantiation is analysed after
               its point of instantiation ([temp.point]) */
            entity_index named = arguments[0].entity;
            /* (or a prvalue, whose class is made where it is) */
            /* (not in a function template or a specialization, whose
               arguments may be dependent) */
            bool made = !named && function_state.active &&
                        !entity_table[function_state.function].instantiation &&
                        arguments[0].category == value_category::prvalue;
            /* (in a specialization's own body, an expression of a type
               that depends on nothing is what it is) */
            /* (a glvalue: a prvalue there may be a deduction of a
               template's own definition, analysed with it) */
            if (!named && function_state.active && instantiation_depth &&
                arguments[0].category != value_category::prvalue &&
                entity_table[function_state.function].instantiation &&
                !depends_on_template_parameter(arguments[0].type))
                made = true;
            /* (a template argument of the template's own specialization,
               a template parameter object among them: Name in
               template <StringLiteral Name> ... W<Name>, deduced as
               StringLiteral x = Name;) */
            if (lone_argument)
                made = true;
            /* (an object of a specialization, in a function that is no
               template's: the class is the argument's whatever names it, a
               variable, a member, a call's result) */
            if (!made && function_state.active &&
                !entity_table[function_state.function].instantiation &&
                !instantiation_depth &&
                !depends_on_template_parameter(arguments[0].type))
                made = true;
            if (!made &&
                (!named ||
                 !entity_table[entity_table[named].enclosing].parameter_scope))
                return not_supported_because(
                    n, "over.match.class.deduct",
                    "class template argument deduction from a specialization "
                    "of itself that is not a parameter");
            if (copy_candidate_wins(ct, argument.entity)) {
                expressions.resize(expressions_before);
                name_uses.resize(uses_before);
                c = argument.entity;
                return analysis_result::well_formed;
            }
            /* a guide that could be as specialized as the copy deduction
               candidate: the guides decide below, and the copy candidate
               gives the argument's own class */
            own_specialization = argument.entity;
        }
    }
    owned_array<template_ref> group;
    for (size_t i = 0; i < function_templates.size(); i++)
        if (function_templates.at_index(i).guide_of == ct)
            group.append(template_ref::at(i));
    const uint32_t rejections_before = guide_lvalue_rejections;
    const size_t refusals_before = unsupported.size();
    if (!group.empty()) {
        owned_array<overload_candidate> candidates;
        owned_array<uint32_t> first_arguments;
        owned_array<template_argument> all;
        owned_array<expression_meaning> call_args;
        bool used_braced = false;
        if (SyntaxElement list = parts.braced_list()) {
            expression_meaning braced_arg;
            if (braced_deduction_elements(list, braced_arg) ==
                    analysis_result::well_formed &&
                braced_arg.braced_known) {
                VTRY(b_added,
                     template_candidates(n, group, {&braced_arg, 1}, candidates,
                                         first_arguments, all, none_value, 0));
                if (!candidates.empty()) {
                    call_args.append(braced_arg);
                    used_braced = true;
                }
            }
        }
        size_t chosen = 0;
        bool chosen_ok = false;
        if (used_braced) {
            owned_array<SyntaxElement> lists;
            lists.append(parts.braced_list());
            bool none_viable = false;
            VTRY(best,
                 best_viable_function(n, candidates, none_value, call_args,
                                      chosen, none_viable, false, lists));
            if (none_viable) {
                candidates.clear();
                first_arguments.clear();
                all.clear();
                used_braced = false;
            } else {
                chosen_ok = true;
            }
        }
        if (!used_braced) {
            VTRY(added, template_candidates(
                            n, group, {arguments.data(), arguments.size()},
                            candidates, first_arguments, all, none_value, 0));
            /* [over.match.class.deduct]/1, [over.match.best]: an lvalue
               argument made the implicit guides no candidates and nothing
               else is one: "no viable constructor or deduction guide" */
            if (candidates.empty() &&
                guide_lvalue_rejections != rejections_before &&
                unsupported.size() == refusals_before)
                return ill_formed(n,
                                  "no constructor or deduction guide is "
                                  "viable for the class template argument "
                                  "deduction",
                                  "over.match.class.deduct");
            if (!candidates.empty()) {
                optional<const owned_array<SyntaxElement> &> lists;
                if (any_braced)
                    lists = clauses;
                /* ([over.best.ics]/4 limits the constructors of a copy-
                   initialization, not the guides: an argument converts by a
                   user-defined conversion to a parameter of the guide's
                   non-deduced type, ArrayRef(p, packed_size)) */
                VTRY(best,
                     best_viable_function(n, candidates, none_value, arguments,
                                          chosen, none_value, true, lists));
                chosen_ok = true;
            }
        }
        if (chosen_ok) {
            /* (the arguments are analysed again by the initialization) */
            expressions.resize(expressions_before);
            name_uses.resize(uses_before);
            /* [over.match.copy]/1, [over.match.list]/1: "In copy-list-
               initialization, if an explicit constructor is chosen, the
               initialization is ill-formed", and an explicit guide is no
               candidate of copy-initialization: not analysed here */
            if (parts.form == InitializerParts::syntax_form::equals &&
                candidates[chosen].template_index) {
                const function_template &guide =
                    function_templates[candidates[chosen].template_index];
                bool explicit_chosen = guide.explicit_guide;
                bool conditional = guide.explicit_conditional;
                SyntaxElement first = guide.declarator[0];
                if (first.is_token() &&
                    first.keyword() == standard_keyword::explicit_) {
                    explicit_chosen = true;
                    SyntaxElement next = guide.declarator[1];
                    if (next.is_token() &&
                        next.is(preprocessing_op_or_punc::LEFT_PARENTHESIS))
                        conditional = true;
                }
                if (conditional)
                    return not_supported_because(
                        n, "over.match.class.deduct",
                        "copy-initialization deducing through a deduction "
                        "guide with a conditional explicit-specifier");
                /* [over.match.class.deduct]/4: the notional constructor has
                   the guide's explicit-specifier; [over.match.list]/1: in
                   copy-list-initialization choosing it is ill-formed */
                if (explicit_chosen && parts.braced_list())
                    return ill_formed(n,
                                      "an explicit deduction guide or "
                                      "constructor is selected in "
                                      "copy-list-initialization",
                                      "over.match.list");
                if (explicit_chosen)
                    return not_supported_because(
                        n, "over.match.class.deduct",
                        "copy-initialization deducing through an explicit "
                        "deduction guide");
            }
            qualified_type function =
                entity_table[candidates[chosen].function].type;
            const struct type &returned =
                type_table[type_table[function.unqualified()]
                               .operand.unqualified()];
            if (returned.kind != type_kind::class_type)
                return not_supported_because(
                    n, "over.match.class.deduct",
                    "a deduction guide whose return type is not a class");
            /* [over.match.best]/2: the copy deduction candidate deduces the
               argument's class; a guide that deduces another one may lose to
               it or to an implicit guide: not told */
            if (own_specialization && returned.entity != own_specialization)
                return not_supported_because(
                    n, "over.match.class.deduct",
                    "class template argument deduction from a "
                    "specialization of itself, beside such a guide");
            c = returned.entity;
            return analysis_result::well_formed;
        }
    }
    if (own_specialization)
        return not_supported_because(
            n, "over.match.class.deduct",
            "class template argument deduction from a "
            "specialization of itself, beside such a guide");
    /* [over.match.class.deduct]/1.1: implicit deduction guides synthesized
       from the primary class template's non-template constructors */
    const function_template ct_rec = function_templates[ct];
    if (ct_rec.definition &&
        ct_rec.definition.is(syntax_kind::class_specifier)) {
        entity_index outer_scope = entity_table[ct_rec.entity].enclosing;
        uint32_t class_name = entity_table[ct_rec.entity].name;
        entity_index saved_scope = current_scope;
        entity_index saved_class = defining_class;
        Qualifiers saved_cv = function_cv;
        RefQualifier saved_ref = function_ref;
        owned_array<parameter_meaning> saved_params =
            static_cast<owned_array<parameter_meaning> &&>(function_parameters);
        entity_index param_scope =
            entity_table.make(entity_kind::block_scope, 0, outer_scope);
        for (uint32_t i = 0; i < ct_rec.parameter_count; i++) {
            entity_index pe =
                template_parameter_entities[ct_rec.first_parameter + i];
            if (entity_table[pe].name)
                entity_table.bind(param_scope, entity_table[pe].name, pe);
        }
        auto members =
            ct_rec.definition.class_specifier().member_specification();
        bool has_constructor = false;
        for (SyntaxElement mem : members.elements()) {
            if (mem.is(syntax_kind::template_declaration)) {
                SyntaxElement inner = mem.template_declaration().declaration();
                if (inner.is(syntax_kind::function_definition,
                             syntax_kind::member_declaration)) {
                    uint32_t at = leading_gnu_attributes(inner.index());
                    if (at < inner.size() &&
                        inner[at].is(syntax_kind::decl_specifier_seq))
                        at++;
                    if (at < inner.size()) {
                        DeclaratorParts ctor(inner[at]);
                        if (ctor.direct && ctor.id.is_identifier() &&
                            tokens.identifier(ctor.id.token()) == class_name &&
                            ctor.parameters())
                            has_constructor = true;
                    }
                }
                continue;
            }
            if (!mem.is(syntax_kind::function_definition,
                        syntax_kind::member_declaration))
                continue;
            uint32_t at = leading_gnu_attributes(mem.index());
            if (at < mem.size() && mem[at].is(syntax_kind::decl_specifier_seq))
                at++;
            if (at >= mem.size())
                continue;
            DeclaratorParts ctor(mem[at]);
            if (!ctor.direct || !ctor.id.is_identifier() ||
                tokens.identifier(ctor.id.token()) != class_name ||
                !ctor.parameters())
                continue;
            has_constructor = true;
            current_scope = param_scope;
            defining_class = 0;
            function_cv = cv_none;
            function_ref = RefQualifier::none;
            function_parameters.clear();
            qualified_type ctor_type = qualified_type::make(
                type_table.fundamental(fundamental_type::void_), cv_none);
            size_t unsup_before = unsupported.size();
            analysis_result fr = analysis_result::well_formed;
            {
                diagnostics_suppressed_if hush(diagnostics, true);
                fr = function(ctor.parameters().index(), ctor_type);
            }
            unsupported.resize(unsup_before);
            current_scope = saved_scope;
            defining_class = saved_class;
            function_cv = saved_cv;
            function_ref = saved_ref;
            function_parameters =
                static_cast<owned_array<parameter_meaning> &&>(saved_params);
            if (fr != analysis_result::well_formed)
                continue;
            const struct type ftype = type_table[ctor_type.unqualified()];
            if (ftype.kind != type_kind::function || ftype.variadic ||
                ftype.parameter_count != arguments.size())
                continue;
            checked_span<const qualified_type> params =
                type_table.parameters(ctor_type.unqualified());
            owned_array<template_argument> values;
            owned_array<bool> set;
            for (uint32_t i = 0; i < ct_rec.parameter_count; i++) {
                values.append(template_argument());
                set.append(false);
            }
            bool ok = true;
            for (uint32_t i = 0; i < ftype.parameter_count && ok; i++) {
                if (braced[i])
                    continue;
                qualified_type atype = arguments[i].type;
                if (type_table[params[i].unqualified()].kind !=
                        type_kind::lvalue_reference &&
                    type_table[params[i].unqualified()].kind !=
                        type_kind::rvalue_reference)
                    atype = qualified_type::make(atype.unqualified(), cv_none);
                ok = deduce_type(params[i], atype, values, set, false);
            }
            if (!ok)
                continue;
            if (default_template_arguments(n, ct, values, set) !=
                analysis_result::well_formed)
                continue;
            expressions.resize(expressions_before);
            name_uses.resize(uses_before);
            return instantiate_class(n, ct, values.data(),
                                     static_cast<uint32_t>(values.size()), c);
        }
        current_scope = saved_scope;
        defining_class = saved_class;
        function_cv = saved_cv;
        function_ref = saved_ref;
        function_parameters =
            static_cast<owned_array<parameter_meaning> &&>(saved_params);
        if (!has_constructor && parts.braced_list() && arguments.size() &&
            !through_alias) {
            owned_array<template_argument> values;
            owned_array<bool> set;
            if (aggregate_deduction(ct, arguments, braced, values, set) &&
                default_template_arguments(n, ct, values, set) ==
                    analysis_result::well_formed) {
                expressions.resize(expressions_before);
                name_uses.resize(uses_before);
                return instantiate_class(n, ct, values.data(),
                                         static_cast<uint32_t>(values.size()),
                                         c);
            }
        }
        /* [over.match.class.deduct]/1.2: if the primary class template has no
           user-declared constructors, an additional fictional function
           template corresponding to a hypothetical default constructor */
        if (!has_constructor && arguments.size() == 0) {
            owned_array<template_argument> values;
            owned_array<bool> set;
            for (uint32_t i = 0; i < ct_rec.parameter_count; i++) {
                values.append(template_argument());
                set.append(false);
            }
            if (default_template_arguments(n, ct, values, set) ==
                analysis_result::well_formed) {
                expressions.resize(expressions_before);
                name_uses.resize(uses_before);
                return instantiate_class(n, ct, values.data(),
                                         static_cast<uint32_t>(values.size()),
                                         c);
            }
        }
    }
    return not_supported_because(
        n, "over.match.class.deduct",
        "class template argument deduction in a form that has no rules");
}

/*
 * [expr.call]/1: "A function call is a postfix expression followed by
 * parentheses containing a possibly empty, comma-separated list of
 * initializer-clauses which constitute the arguments to the function.  ...
 * For a call to a non-member function or to a static member function, the
 * postfix expression shall be either an lvalue that refers to a function
 * (in which case the function-to-pointer standard conversion is suppressed
 * on the postfix expression), or a prvalue of function pointer type."
 *
 * The function a name finds is one, not an overload set (analysis holds
 * the name of a function declared twice with different parameters), so
 * overload resolution ([over.match]) has one candidate: viable or not.
 */
analysis_result semantic_analysis::call(SyntaxRef n, expression_meaning &m)
{
    /* postfix-expression ( expression-list_opt ); a functional cast's
       simple-type-specifier ( expression-list_opt ) is none */
    PostfixOperationCall syntax = n.postfix_operation().call();
    SyntaxElement callee = syntax.callee();
    SyntaxElement arguments_written = syntax.arguments();
    SyntaxElement parenthesis = syntax.parenthesis();
    if (!syntax) {
        PostfixOperationTypeConversion conversion =
            n.postfix_operation().type_conversion();
        callee = conversion.type();
        arguments_written = conversion.arguments();
        parenthesis = conversion.parenthesis();
        if (!parenthesis)
            return not_supported_because(
                n, "expr.call", "a call without a parenthesized argument list");
    }
    /* [expr.prim.paren]/1: (std::max)(a, b) calls what std::max names; the
       parentheses only keep argument-dependent lookup away
       ([basic.lookup.argdep]/1), which a qualified name has none of */
    SyntaxElement within = callee;
    while (within.is(syntax_kind::primary_expression) && within.size() == 3 &&
           within[0].is(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        within = within[1];
    /* ((f<T>)(a): the template-id's function templates are the
       candidates, their remaining arguments deduced from the call's,
       googletest's (PrintSmartPointer<T>)(ptr, os, 0); the parentheses
       keep argument-dependent lookup away, [basic.lookup.argdep]/1) */
    bool parenthesized_template_id =
        within != callee && within.is(syntax_kind::simple_template_id);
    if (within.is(syntax_kind::qualified_id) || parenthesized_template_id)
        callee = within;
    if (builtin_addressof_call(n))
        return builtin_addressof(n, m);
    if (builtin_shufflevector_call(n))
        return builtin_shufflevector(n, m);
    if (builtin_complex_call(n))
        return builtin_complex(n, m);
    /* [expr.prim.id.dtor]/2: a destructor's name is a call's callee alone */
    PostfixOperationMemberAccess access =
        callee.postfix_operation().member_access();
    if (access && !access.template_keyword() && destructor_id(access.member()))
        return destructor_call(n, m);
    owned_array<SyntaxElement> arguments;
    /* [temp.variadic]/5: the arguments, pack expansions instantiated: each
       analysed now, one per element of the packs its pattern names */
    owned_array<expression_meaning> expanded;
    if (SyntaxElement c = arguments_written) {
        if (c.is(syntax_kind::initializer_list)) {
            owned_array<SyntaxElement> written;
            owned_array<bool> expansion;
            if (!expansion_list(c, written, expansion))
                return not_supported_because(
                    n, "temp.variadic",
                    "a call argument list with an unhandled pack expansion");
            bool any = false;
            for (bool x : expansion)
                any = any || x;
            for (size_t i = 0; i < written.size(); i++) {
                SyntaxElement a = written[i];
                if (!any) {
                    arguments.append(a);
                    continue;
                }
                if (a.is(syntax_kind::braced_init_list))
                    return not_supported_because(
                        n, "temp.variadic",
                        "a pack expansion of a braced-init-list argument");
                if (!expansion[i]) {
                    expression_meaning e;
                    VTRY(r, expression(a, e));
                    arguments.append(a);
                    expanded.append(e);
                    continue;
                }
                uint32_t count = 0;
                token_index end = first_token(a) + 1;
                if (!a.is_token())
                    end = a.end_token();
                if (!expansion_count(first_token(a), end, count))
                    return not_supported_because(
                        n, "temp.variadic",
                        "an argument pack expansion whose length cannot be "
                        "determined");
                for (uint32_t k = 0; k < count; k++) {
                    expression_meaning e;
                    VTRY(r, expansion_element_expression(a, k, e));
                    arguments.append(a);
                    expanded.append(e);
                }
            }
        } else {
            arguments.append(c);
        }
    }
    expression_meaning f;
    analysis_result r = analysis_result::well_formed;
    {
        /* [over.match.funcs]/8: "In each case where a candidate is a
           function template, candidate function template specializations
           are generated using template argument deduction"; the name is a
           function template's alone */
        token_index name = 0;
        template_ref ft = 0;
        bool qualified = false;
        owned_array<template_argument> specified;
        /* [class.mfct.non-static]/2: a member function template's name
           in a member function of its class (or a class derived from
           it), called on (*this); [expr.prim.id.qual]/2: through a class's
           name, [class.mfct.non-static]/3 */
        entity_index held = 0;
        entity_index named_in = 0;
        owned_array<SyntaxElement> written;
        SyntaxRef written_at = 0;
        VTRY_SET(r, member_callee(callee, held, named_in, written, written_at));
        if (held) {
            bool ambiguous = false;
            entity_index from = current_class();
            /* [class.access.base]/5: only a qualified name has a naming
               class of its own; an unqualified one is named where the
               lookup found it, as before */
            entity_index qualified_in = named_in;
            if (!named_in)
                named_in = entity_table[held].enclosing;
            /* (*this) is the object where this class is, or is derived
               from, the class the name is of; elsewhere (a static member
               function, a nested class's member, a default argument) there
               is no object, and only a static member function can be
               called ([class.static.mfct]/2) */
            bool related = from && (named_in == from ||
                                    base_step(from, named_in, ambiguous));
            if (ambiguous)
                return not_supported_because(
                    n, "temp.mem",
                    "a call naming a member through an ambiguous base class");
            expression_meaning object;
            bool has_object = related && has_this_object();
            if (has_object)
                VTRY_SET(r, this_object(n.first_token(), object));
            owned_array<expression_meaning> early;
            for (const expression_meaning &e : expanded)
                early.append(e);
            optional<const expression_meaning &> implied;
            if (has_object)
                implied = object;
            optional<const owned_array<SyntaxElement> &> as_written;
            if (written_at)
                as_written = written;
            /* [class.access.base]/5: named in the class the callee's
               nested-name-specifier names (a using-declaration there
               gave the member its access) */
            return member_template_call(n, held, implied, arguments, early,
                                        as_written, written_at, m,
                                        qualified_in);
        }
        adl_template_found = false;
        {
            scoped_value<bool> adl_allowed(adl_template_calls,
                                           !parenthesized_template_id);
            VTRY_SET(r,
                     template_callee(callee, name, ft, specified, qualified));
        }
        if (parenthesized_template_id)
            qualified = true;
        if (ft || adl_template_found) {
            adl_template_found = false;
            owned_array<expression_meaning> early;
            for (const expression_meaning &e : expanded)
                early.append(e);
            {
                resolving_call scope(resolving_calls);
                VTRY_SET(r, template_call(n, name, ft, specified, qualified,
                                          arguments, early, f));
            }
            return call_with(n, f, f.type, 0, 0, arguments, early, m);
        }
    }
    /* the arguments analysed before the function is known, for
       argument-dependent lookup or overload resolution: each one's
       meaning, or none for a braced-init-list (which has no type) */
    owned_array<expression_meaning> early;
    /* the functions argument-dependent lookup found, with unqualified
       lookup's */
    owned_array<entity_index> found_by_adl;
    bool looked_up = false;
    /* the namespace whose functions declared after the template are no
       candidates ([temp.dep.candidate]/1) */
    entity_index hides_late = 0;
    /* (0 is the global namespace: hiding is its own flag) */
    bool hiding_late = false;
    entity_index late_associated = 0;
    token_index adl_token = 0;
    uint32_t adl_name = 0;
    if (callee.is_token() && callee.is_identifier()) {
        adl_token = callee.token();
        adl_name = tokens.identifier(adl_token);
    } else if (auto op = callee.operator_function_id()) {
        declarator_meaning dm;
        VTRY_SET(r, operator_function_id(op, dm));
        adl_token = dm.id;
        adl_name = tokens.identifier(adl_token);
    }
    if (adl_token) {
        /* [basic.lookup.argdep]/3: "Let X be the lookup set produced by
           unqualified lookup and let Y be the lookup set produced by argument
           dependent lookup (defined as follows).  If X contains (3.1) a
           declaration of a class member, or (3.2) a block-scope function
           declaration that is not a using-declaration, or (3.3) a declaration
           that is neither a function nor a function template then Y is empty.
           Otherwise Y is the set of declarations found in the namespaces
           associated with the argument types as described below.  The set of
           declarations found by the lookup of the name is the union of X and
           Y." */
        token_index t = adl_token;
        uint32_t name = adl_name;
        owned_array<entity_index> declared;
        collected_names = &declared;
        lookup_result x = lookup_unqualified(name, lookup_filter::any);
        collected_names = nullptr;
        /* [namespace.udir]/6: functions of several namespaces (nominated by
           using-directives) are one overload set */
        bool several = functions_of_several_namespaces(x, declared);
        /* [temp.res]/10: an instantiation does not see the functions
           declared after its template; a namespace with both earlier and
           later ones is not told apart */
        if (several && lookup_horizon) {
            owned_array<entity_index> earlier;
            for (entity_index d : declared) {
                bool late = false, before = false;
                for (entity_index o : overloads_of(d)) {
                    uint32_t at = entity_table[o].first_declaration;
                    if (at && entity_table.declaration(at).node.first_token() >
                                  lookup_horizon)
                        late = true;
                    else
                        before = true;
                }
                if (late && before)
                    several = false;
                if (!late)
                    earlier.append(d);
            }
            several = several && !earlier.empty();
            if (several) {
                declared.resize(0);
                for (entity_index d : earlier)
                    declared.append(d);
            }
        }
        /* ([lex.name]/3 reserves __builtin_x to the implementation: a
           builtin function, found by the call's analysis of the name) */
        bool dependent =
            several || (!x.ambiguous && !x.unknown && !builtin_spelled(name));
        if (x.entity) {
            const entity &fx = entity_table[x.entity];
            dependent = fx.kind == entity_kind::function &&
                        is_namespace(fx.enclosing) &&
                        (is_namespace(x.found_in) ||
                         entity_table.bound_by_using(x.found_in, name));
            /* (3.2) the block also declares a function of the name that is
               no using-declaration */
            for (const UsingHiddenType &b : block_function_scopes)
                if (b.scope == x.found_in && b.name == name)
                    dependent = false;
        }
        if (dependent && !expanded.empty()) {
            owned_array<qualified_type> types;
            for (const expression_meaning &e : expanded) {
                types.append(e.type);
                early.append(e);
            }
            owned_array<entity_index> set;
            if (x.entity)
                set.append(x.entity);
            if (several)
                for (entity_index d : declared)
                    set.append(d);
            if (!argument_dependent_lookup(name, types, set) || set.empty() ||
                (!x.entity && !several))
                return not_supported_because(
                    n, "basic.lookup.argdep",
                    "argument-dependent lookup that failed or found nothing "
                    "for a name");
            for (entity_index e : set)
                overload_set(e, found_by_adl);
            if (several) {
                r = with_value(overloaded_callee, t,
                               [&] { return named_entity(t, set[0], f); });
                if (r != analysis_result::well_formed)
                    return r;
                looked_up = true;
            }
        } else if (dependent) {
            owned_array<qualified_type> types;
            for (SyntaxElement a : arguments) {
                expression_meaning e;
                function_set named_set;
                if (named_function_set(a, named_set)) {
                    /* [basic.lookup.argdep]/2: "If an argument is the name
                       or address of an overload set, its associated
                       entities and namespaces are the union of those
                       associated with each of the members of the set";
                       the argument is analysed for its parameter
                       ([over.over], call_with) */
                    e.overload_name = named_set.at;
                    for (entity_index f2 : named_set.functions)
                        types.append(entity_table[f2].type);
                } else if (!a.is(syntax_kind::braced_init_list)) {
                    VTRY_SET(r, passed_expression(a, e));
                    types.append(e.type);
                }
                early.append(e);
            }
            owned_array<entity_index> set;
            if (x.entity)
                set.append(x.entity);
            if (several)
                for (entity_index d : declared)
                    set.append(d);
            owned_array<entity_index> held;
            if (!argument_dependent_lookup(name, types, set, 0, held))
                return not_supported_because(
                    n, "basic.lookup.argdep",
                    "argument-dependent lookup that could not be completed");
            /* [temp.dep.candidate]/1: of the functions declared after the
               template, only argument-dependent lookup's are candidates,
               and only for a dependent call.  Whether this one is is not
               known here: those of an associated namespace are candidates
               marked late (as an operator's) */
            entity_index first_early = 0;
            if (x.past_horizon) {
                owned_array<entity_index> associated_classes, associated_spaces;
                if (!associated_namespaces(types, associated_classes,
                                           associated_spaces))
                    return not_supported_because(
                        n, "basic.lookup.argdep",
                        "a call whose associated namespaces could not be "
                        "determined");
                bool associated = false;
                for (entity_index space : associated_spaces)
                    if (space == x.found_in)
                        associated = true;
                if (!held.empty() || several)
                    return not_supported_because(
                        n, "temp.dep.candidate",
                        "functions declared after the template beside "
                        "function templates or other namespaces' functions");
                if (associated)
                    late_associated = x.found_in;
                else {
                    hides_late = x.found_in;
                    hiding_late = true;
                }
                for (entity_index o = x.entity; o && !first_early;
                     o = entity_table[o].details().next_overload)
                    if (!declared_past_horizon(o, x.found_in))
                        first_early = o;
            }
            if (!held.empty()) {
                /* (the other templates and non-template functions ADL found
                   join the first's, the candidates of template_call) */
                template_ref found_template = function_template_of(held[0]);
                if (!found_template)
                    return not_supported_because(
                        n, "basic.lookup.argdep",
                        "a held argument-dependent lookup result that is not a "
                        "function template");
                owned_array<template_argument> specified;
                {
                    resolving_call scope(resolving_calls);
                    /* [basic.lookup.argdep]/3: what unqualified lookup
                       found stays a candidate beside them */
                    if (x.entity &&
                        entity_table[x.entity].kind == entity_kind::function)
                        using_directive_functions.append(x.entity);
                    if (several)
                        for (entity_index d : declared)
                            using_directive_functions.append(d);
                    VTRY_SET(r, template_call(n, t, found_template, specified,
                                              false, arguments, early, f));
                }
                return call_with(n, f, f.type, 0, 0, arguments, early, m);
            }
            /* the functions of the sets found: [over.call.func]/3's
               candidate functions */
            for (entity_index e : set)
                overload_set(e, found_by_adl);
            if (first_early) {
                /* the callee named here: its own lookup would not tell
                   the later declarations apart */
                r = with_value(overloaded_callee, t,
                               [&] { return named_entity(t, first_early, f); });
                if (r != analysis_result::well_formed)
                    return r;
                looked_up = true;
            } else if (!x.entity && !set.empty()) {
                /* found by argument-dependent lookup alone: no claim is
                   made about the name, which names nothing elsewhere */
                r = with_value(overloaded_callee, t,
                               [&] { return named_entity(t, set[0], f); });
                if (r != analysis_result::well_formed)
                    return r;
                looked_up = true;
            } else if (!substituting && !x.entity && set.empty() &&
                       !x.unknown && !x.ambiguous) {
                /* [basic.lookup.argdep]/2: arguments of no class,
                   enumeration or pointer to function type have no
                   associated namespace: nothing else is looked in */
                owned_array<entity_index> classes, spaces;
                size_t spelled_length = 0;
                const char *spelled =
                    tokens.pp.identifier_spelling(name - 1, &spelled_length);
                bool associated = associated_namespaces(types, classes, spaces);
                /* [lex.name]/3: an identifier with a double underscore is
                   reserved to the implementation, which may declare it as
                   a builtin at its use (__sync_fetch_and_add_4) */
                bool implementation =
                    builtin_spelled(name) ||
                    (spelled_length >= 2 && spelled[0] == '_' &&
                     spelled[1] == '_') ||
                    clang_has_builtin(tokens.files.behavior, spelled,
                                      spelled_length);
                if (associated && classes.empty() && spaces.empty() &&
                    !implementation && !declaration_not_parsed_seen)
                    return ill_formed_at_token(
                        t, "use of an undeclared identifier",
                        "basic.lookup.unqual");
                /* [temp.dep.candidate]/1: the associated namespaces may
                   still get a declaration of the name before the point of
                   instantiation, the end of the translation unit */
                bool sync_builtin =
                    spelled_length > 7 && !memcmp(spelled, "__sync_", 7);
                if (associated && instantiation_depth && !sync_builtin &&
                    !builtin_spelled(name) &&
                    !clang_has_builtin(tokens.files.behavior, spelled,
                                       spelled_length))
                    note_late_undeclared_call(t, name, spaces);
            } else if (substituting && !x.entity && set.empty() && !x.unknown &&
                       !x.ambiguous) {
                /* [basic.lookup.argdep]: neither unqualified lookup nor
                   argument-dependent lookup found any declaration during
                   template substitution (SFINAE, e.g. fmt's format_as) */
                size_t spelled_length = 0;
                const char *spelled =
                    tokens.pp.identifier_spelling(name - 1, &spelled_length);
                if (!builtin_spelled(name) &&
                    !clang_has_builtin(tokens.files.behavior, spelled,
                                       spelled_length))
                    return ill_formed_at_token(
                        t, "use of an undeclared identifier",
                        "basic.lookup.unqual");
            }
        }
    }
    if (!expanded.empty() && early.empty())
        for (const expression_meaning &e : expanded)
            early.append(e);
    if (!looked_up) {
        /* (restored, not cleared: this call may be in the callee's name of
           another, a default template argument of its qualifier,
           [temp.arg]/4, which must stay that call's callee) */
        scoped_value named_callee(overloaded_callee, callee_name(callee));
        /* [over.call.func]/3: (f)(a) calls the functions f names, which
           are its candidates; the parentheses only keep argument-dependent
           lookup away (googletest's (VoidifyPointer)(ptr.get())) */
        if (!overloaded_callee && within != callee && within.is_identifier()) {
            lookup_result named = lookup_unqualified(
                tokens.identifier(within.token()), lookup_filter::any);
            if (named.entity &&
                entity_table[named.entity].kind == entity_kind::function)
                overloaded_callee = within.token();
        }
        scoped_value has_arguments(callee_has_arguments, !arguments.empty());
        member_template_name = 0;
        r = expression(callee, f);
    }
    if (entity_index held = member_template_name) {
        member_template_name = 0;
        if (r != analysis_result::well_formed)
            return r;
        expression_meaning object = member_template_object;
        entity_index through = member_template_through;
        member_template_through = 0;
        owned_array<SyntaxElement> written;
        for (SyntaxElement w : member_template_written)
            written.append(w);
        SyntaxRef written_at = member_template_written_at;
        member_template_written.clear();
        member_template_written_at = 0;
        optional<const owned_array<SyntaxElement> &> as_written;
        if (written_at)
            as_written = written;
        return member_template_call(n, held, object, arguments, early,
                                    as_written, written_at, m, through);
    }
    if (r != analysis_result::well_formed)
        return r;
    /* [ext:clang_builtin_functions] __builtin_invoke is the call of its
       first argument with the others (builtin-invoke.cpp) */
    if (f.entity && entity_table[f.entity].details().gnu_builtin_row &&
        gnu_builtin_at(entity_table[f.entity].details().gnu_builtin_row).form ==
            builtin_form::invoke) {
        owned_array<expression_meaning> ops;
        if (early.size() == arguments.size()) {
            for (const expression_meaning &e : early)
                ops.append(e);
        } else {
            for (SyntaxElement a : arguments) {
                if (a.is(syntax_kind::braced_init_list))
                    return not_supported_because(
                        n, "expr.call",
                        "a braced argument in a call of a class object");
                expression_meaning e;
                VTRY_SET(r, expression(a, e));
                ops.append(e);
            }
        }
        return builtin_invoke(n, f.entity, arguments, ops, m);
    }
    if (type_table[f.type.unqualified()].kind == type_kind::class_type) {
        /* [over.call]/1: "where the postfix-expression is of class type,
           the operator function is selected by overload resolution
           ([over.call.object])" and the expression "interpreted as
           postfix-expression . operator () (expression-list_opt)" */
        owned_array<SyntaxElement> operand_syntax;
        owned_array<expression_meaning> operands;
        operand_syntax.append(callee);
        operands.append(f);
        for (size_t i = 0; i < arguments.size(); i++) {
            SyntaxElement a = arguments[i];
            expression_meaning e;
            if (a.is(syntax_kind::braced_init_list)) {
                /* [over.ics.list]: left to overload resolution and call_with
                   via operand_syntax */
            } else if (i < expanded.size() &&
                       expanded.size() == arguments.size()) {
                /* [temp.variadic]/5: an element of a pack expansion,
                   analysed above */
                e = expanded[i];
            } else {
                VTRY_SET(r, expression(a, e));
            }
            operand_syntax.append(a);
            operands.append(e);
        }
        bool handled = false;
        r = overloaded_operator(n, parenthesis.token(),
                                preprocessing_op_or_punc::LEFT_PARENTHESIS,
                                false, operand_syntax, operands, handled, m);
        if (r != analysis_result::well_formed || handled)
            return r;
        /* [over.call.object]/2-3: the surrogate call function of the one
           conversion to a pointer to function: the call is of the converted
           object */
        bool surrogate_converted = false;
        qualified_type surrogate =
            sole_surrogate_target(type_table[f.type.unqualified()].entity);
        if (surrogate.unqualified() &&
            arguments.size() + 1 == operands.size()) {
            VTRY_VALUE(converted,
                       conversion_function_call(n, f, surrogate, false));
            surrogate_converted = converted;
        }
        /* [over.call.object]/2: if the class has no viable operator() and no
           conversion functions (no surrogate call functions), calling it is
           ill-formed in a substitution context */
        if (!surrogate_converted) {
            if (substituting &&
                !converts_to_callable(type_table[f.type.unqualified()].entity))
                return ill_formed(n,
                                  "called object type is not a function or "
                                  "function pointer",
                                  "over.call.object");
            return ill_formed(n,
                              "no operator() or surrogate call function takes "
                              "these arguments",
                              "over.call.object");
        }
    }
    qualified_type function_type = f.type;
    /* [expr.call]/2: "For a call to a non-static member function, the
       postfix expression shall be an implicit ([class.mfct.non-static],
       [class.static]) or explicit class member access whose id-expression
       is a function member name" */
    uint32_t object = 0;
    entity_index member = 0;
    if (f.node &&
        semantics[f.node].kind == semantic_kind::bound_member_function) {
        object = semantics[f.node].a;
        member = semantics[f.node].entity_b();
    } else if (f.node &&
               semantics[f.node].kind == semantic_kind::member_pointer_access &&
               type_table[f.type.unqualified()].kind == type_kind::function) {
        /* [expr.mptr.oper]/6: "If the result of .* or ->* is a function,
           then that result can be used only as the operand for the
           function call operator ()": the call's object is the access's
           (lowering adjusts it and finds the function) */
    } else if (type_table[f.type.unqualified()].kind != type_kind::function ||
               f.category != value_category::lvalue) {
        VTRY_SET(r, operand_value(n, f));
        const struct type pointer = type_table[f.type.unqualified()];
        if (pointer.kind == type_kind::pointer &&
            type_table[pointer.operand.unqualified()].kind ==
                type_kind::function) {
            function_type = pointer.operand;
        } else {
            if (fundamental_of(f.type) == fundamental_type::none &&
                !is_pointer(f.type) &&
                type_table[f.type.unqualified()].kind != type_kind::enumeration)
                return not_supported_because(
                    n, "expr.call",
                    "a call of an operand of an unhandled type");
            return ill_formed(n,
                              "the postfix expression shall be either an "
                              "lvalue that refers to a function or a prvalue "
                              "of function pointer type",
                              "expr.call");
        }
    }
    /* [over.call.func]/3: the candidate functions of the name's overload
       set, one or more */
    entity_index named = member;
    if (!named && f.node && semantics[f.node].kind == semantic_kind::entity &&
        f.entity && entity_table[f.entity].kind == entity_kind::function)
        named = f.entity;
    owned_array<entity_index> set;
    /* [class.conv.fct]/1: a conversion-function-id names the one
       conversion function to its type (member_access) */
    if (named && entity_table[named].conversion_function)
        set.append(named);
    else if (named)
        overload_set(named, set);
    for (entity_index e : found_by_adl)
        overload_set(e, set);
    if (hiding_late) {
        size_t kept = 0;
        for (entity_index e : set)
            if (!declared_past_horizon(e, hides_late))
                set[kept++] = e;
        set.resize(kept);
    }
    if (!object && !member && !set.empty() && f.node &&
        entity_table[set[0]].explicit_object && has_this_object()) {
        /* [over.call.func]/3: an unqualified call in a member function:
           the implied object argument is (*this) */
        entity_index from = current_class();
        entity_index in = entity_table[set[0]].enclosing;
        bool ambiguous = false;
        if (from && (in == from || base_step(from, in, ambiguous)) &&
            !ambiguous) {
            expression_meaning self;
            VTRY_SET(r, this_pointer(semantics[f.node].at, self));
            object = self.node;
            member = set[0];
        }
    }
    if (object && member && entity_table[member].explicit_object)
        return explicit_object_call(n, f, object, set, arguments, early, m);
    if (set.size() > 1 || (hiding_late && set.size() == 1)) {
        {
            resolving_call scope(resolving_calls);
            scoped_value<entity_index> late(late_candidates_in,
                                            late_associated);
            VTRY_SET(r, resolve_call(n, arguments, early, set, object, f));
        }
        function_type = f.type;
        if (!member && f.node &&
            semantics[f.node].kind == semantic_kind::bound_member_function) {
            /* (resolve_call's implied (*this)) */
            object = semantics[f.node].a;
            member = semantics[f.node].entity_b();
        }
        if (member) {
            if (semantics[f.node].kind ==
                semantic_kind::bound_member_function) {
                member = semantics[f.node].entity_b();
                /* the object of a set from several bases is the derived
                   class's (member_access): the base subobject of the
                   function chosen, [class.derived]/1 */
                VTRY_SET(r, object_to_member_class(semantics[f.node].at, member,
                                                   object));
            } else {
                /* [expr.ref]/1: the object of a static member function
                   chosen is evaluated, as a comma's left operand */
                if (object)
                    f.node =
                        expression_node(semantic_kind::comma, f,
                                        semantics[f.node].at, object, f.node);
                object = 0;
                member = 0;
            }
        }
    } else if (set.size() == 1 && f.node) {
        /* the one function the name names is the function called (its use
           is not the name's, a callee's), and [dcl.fct.def.delete]/2's
           reference to it if deleted, followed in a substitution, where it
           is a failure (a requires-expression's): elsewhere the call of a
           template's definition may not be resolved yet */
        if (substituting) {
            VTRY(du, deleted_use(semantics[f.node].at, set[0]));
        } else {
            VTRY(du, unavailable_use(semantics[f.node].at, set[0]));
        }
    }
    return call_with(n, f, function_type, object, member, arguments, early, m);
}

/*
 * [over.match.funcs]/4 (C++23): the member functions of set, which have an
 * explicit object parameter, take the object expression (the address node
 * object's operand) as their first argument ([expr.call]/7 initializes the
 * parameter from it): the call x.f(a) is f(x, a) of static-like functions.
 * Kept out of the call's own function: that one recurses with every
 * nested instantiation.
 */
analysis_result semantic_analysis::explicit_object_call(
    SyntaxRef n, expression_meaning &f, uint32_t object,
    const owned_array<entity_index> &set,
    const owned_array<SyntaxElement> &arguments,
    owned_array<expression_meaning> &early, expression_meaning &m)
{
    for (entity_index e : set)
        if (!entity_table[e].explicit_object)
            return not_supported_because(n, "over.match.funcs",
                                         "member functions with and without "
                                         "an explicit object parameter in "
                                         "one set");
    expression_meaning self;
    if (semantics[object].kind == semantic_kind::address) {
        uint32_t operand = semantics[object].a;
        self.node = operand;
        self.type = semantics[operand].type;
        self.category = semantics[operand].category;
        self.evaluation = semantics[operand].evaluation;
        self.value = semantics[operand].value;
    } else {
        /* the implied (*this): the pointer's object */
        self.type = type_table[semantics[object].type.unqualified()].operand;
        self.category = value_category::lvalue;
        self.evaluation = constness::not_constant;
        self.node = expression_node(semantic_kind::indirection, self,
                                    semantics[f.node].at, object);
    }
    owned_array<expression_meaning> all;
    all.append(self);
    for (const expression_meaning &e : early)
        all.append(e);
    owned_array<SyntaxElement> syntax;
    syntax.append(SyntaxElement{});
    for (SyntaxElement a : arguments)
        syntax.append(a);
    /* the callee: the function, as a named entity */
    expression_meaning named_callee;
    named_callee.type = entity_table[set[0]].type;
    named_callee.category = value_category::lvalue;
    named_callee.evaluation = constness::constant;
    named_callee.entity = set[0];
    named_callee.node = expression_node(semantic_kind::entity, named_callee,
                                        semantics[f.node].at, set[0].index());
    f = named_callee;
    if (set.size() > 1) {
        resolving_call scope(resolving_calls);
        VTRY(r, resolve_call(n, syntax, all, set, 0, f));
    }
    scoped_value<entity_index> callee_scope(explicit_object_callee, f.entity);
    return call_with(n, f, f.type, 0, 0, syntax, all, m);
}

/*
 * A call whose name is a function template's ([temp.fct]): the arguments
 * analysed, the template arguments deduced from them
 * ([temp.deduct.call]), the specialization instantiated ([temp.inst]) and
 * named.  [basic.lookup.argdep]/3's lookup set Y may add functions of the
 * arguments' associated namespaces, which overload resolution would weigh
 * against the specialization: not analysed.
 */
analysis_result semantic_analysis::template_callee(
    SyntaxElement callee, token_index &name, template_ref &function_template,
    owned_array<template_argument> &specified, bool &qualified)
{
    name = 0;
    function_template = 0;
    qualified = false;
    /* the explicit template arguments an earlier callee kept for
       template_call, which an error kept it from reaching */
    overloaded_written.clear();
    overloaded_written_expansion.clear();
    overloaded_written_at = SyntaxRef();
    if (auto op = callee.operator_function_id()) {
        /* [over.call.func]/3: operator<(a, b) names the function templates
           of that operator found by unqualified lookup too */
        declarator_meaning function_name;
        VTRY(r, operator_function_id(op, function_name));
        name = function_name.id;
        lookup_result x =
            lookup_unqualified(tokens.identifier(name), lookup_filter::any);
        if (!x.entity)
            function_template = function_template_of(x.unknown_entity);
        return analysis_result::well_formed;
    }
    if (callee.is_token()) {
        if (tokens[callee.token()].kind != token_kind::identifier)
            return analysis_result::well_formed;
        name = callee.token();
        lookup_result x =
            lookup_unqualified(tokens.identifier(name), lookup_filter::any);
        function_template = function_template_of(x.unknown_entity);
        return analysis_result::well_formed;
    }
    /* (the uses a callee that is no template's records are recorded
       again by its analysis as an expression) */
    size_t uses_before = name_uses.size();
    analysis_result r = template_callee_parts(callee, name, function_template,
                                              specified, qualified);
    if (!function_template)
        name_uses.resize(uses_before);
    return r;
}

/*
 * [over.call.func]/3: the callee of a call, named by a member function
 * template of a class: an unqualified name or template-id
 * (f, f<T>), or a class-qualified one (X::f, X::template f<T>); held is
 * the held name of the member function templates (and the functions of
 * their chain) it found, named_in the class of a qualified name, written
 * the explicit template arguments of a template-id (written_at its
 * syntax).  held is 0 for anything else.
 */
analysis_result semantic_analysis::member_callee(
    SyntaxElement callee, entity_index &held, entity_index &named_in,
    owned_array<SyntaxElement> &written, SyntaxRef &written_at)
{
    held = 0;
    named_in = 0;
    written_at = 0;
    SyntaxElement id = callee;
    nominated_scope scope;
    bool qualified = false;
    if (callee.is(syntax_kind::qualified_id)) {
        bool keyword =
            callee.size() == 3 && callee[1].is(standard_keyword::template_);
        if ((callee.size() != 2 && !keyword) ||
            !callee[0].is(syntax_kind::nested_name_specifier))
            return analysis_result::well_formed;
        id = callee[callee.size() - 1];
        qualified = true;
    }
    token_index name = 0;
    if (id.is_token()) {
        if (!id.is_identifier())
            return analysis_result::well_formed;
        name = id.token();
    } else if (SyntaxElement t = id.simple_template_id().template_name()) {
        name = t.token();
    } else if (auto function = id.operator_function_id()) {
        /* [over.call]: operator@(args), an operator function's name
           called as a function (json's operator[](T* key) calling
           operator[](key_type(key))) */
        declarator_meaning function_name;
        VTRY(r, operator_function_id(function, function_name));
        name = function_name.id;
    } else if (id.is(syntax_kind::template_id) && id.size() >= 3 &&
               id[0].operator_function_id()) {
        /* [temp.names]/1: operator-function-id <
           template-argument-list > (abseil's operator<< <char>(v)) */
        name_operator_function(id[0].operator_function_id());
        name = id[0].operator_function_id().operator_keyword().token();
    } else {
        return analysis_result::well_formed;
    }
    lookup_result x;
    /* (the uses a callee that is no member template's records are recorded
       again by its analysis) */
    size_t uses_before = name_uses.size();
    if (qualified) {
        VTRY(r, nested_name_specifier(callee[0]).into(scope));
        if (is_namespace(scope.entity) ||
            entity_table[scope.entity].kind != entity_kind::class_type) {
            name_uses.resize(uses_before);
            return analysis_result::well_formed;
        }
        /* [class.copy.assign]/2: C::operator=(x) names the implicit copy
           and move assignment operators too, which are candidates beside
           the class's operator= templates */
        if (tokens.identifier(name) ==
            operator_name(preprocessing_op_or_punc::EQUAL)) {
            VTRY(declared, named_assignment_operators(scope.entity, callee));
        }
        x = lookup_qualified(scope.entity, tokens.identifier(name),
                             lookup_filter::any);
        named_in = scope.entity;
    } else {
        x = lookup_unqualified(tokens.identifier(name), lookup_filter::any);
    }
    if (x.unknown && !x.entity && !x.ambiguous &&
        member_function_template_of(x.unknown_entity))
        held = x.unknown_entity;
    else if (x.entity && !x.ambiguous &&
             entity_table[x.entity].details().member_templates)
        held = x.entity;
    if (!held) {
        named_in = 0;
        name_uses.resize(uses_before);
        return analysis_result::well_formed;
    }
    if (id.is(syntax_kind::simple_template_id) ||
        id.is(syntax_kind::template_id)) {
        owned_array<bool> expansion;
        VTRY(r, written_arguments_of(id, written, expansion));
        written_at = id.index();
    }
    return analysis_result::well_formed;
}

/*
 * [temp.names]/1: the template-arguments of the simple-template-id id,
 * one element each; [temp.variadic]/5: an item may be followed by an
 * ellipsis (a lone argument is the template-id's own child), marked in
 * expansion.
 */
analysis_result
semantic_analysis::written_arguments_of(SyntaxElement id,
                                        owned_array<SyntaxElement> &written,
                                        owned_array<bool> &expansion)
{
    for (uint32_t i = 2; i + 1 < id.size(); i++) {
        /* [temp.variadic]/5: an item may be followed by an ellipsis
           (a lone argument is the template-id's own child) */
        if (id[i].is(preprocessing_op_or_punc::ELLIPSIS)) {
            if (written.empty() || expansion.back())
                return not_supported_because(
                    id.index(), "temp.variadic",
                    "a misplaced ellipsis in explicit template arguments");
            expansion.back() = true;
        } else if (id[i].is(syntax_kind::template_argument_list)) {
            if (!expansion_list(id[i], written, expansion))
                return not_supported_because(id.index(), "temp.variadic",
                                             "an unhandled pack expansion in "
                                             "explicit template arguments");
        } else {
            written.append(id[i]);
            expansion.append(false);
        }
    }
    /* a type-id that ends in the ellipsis: its pattern the type-id
       before it */
    for (size_t w = 0; w < written.size(); w++)
        if (written[w].is(syntax_kind::type_id) && written[w].size() == 2 &&
            written[w][1].is(preprocessing_op_or_punc::ELLIPSIS)) {
            if (expansion[w])
                return not_supported_because(
                    id.index(), "temp.variadic",
                    "a doubly expanded explicit template argument");
            expansion[w] = true;
        }
    return analysis_result::well_formed;
}

analysis_result semantic_analysis::template_callee_parts(
    SyntaxElement callee, token_index &name, template_ref &function_template,
    owned_array<template_argument> &specified, bool &qualified)
{
    SyntaxElement id = callee;
    nominated_scope scope;
    if (callee.is(syntax_kind::qualified_id)) {
        /* [namespace.qual]: a function template of a namespace;
           [expr.prim.id.qual]/2: a member function template of a class,
           with the keyword template ([temp.names]/4) or without */
        bool keyword =
            callee.size() == 3 && callee[1].is(standard_keyword::template_);
        if ((callee.size() != 2 && !keyword) ||
            !callee[0].is(syntax_kind::nested_name_specifier))
            return analysis_result::well_formed;
        id = callee[callee.size() - 1];
        VTRY(r, nested_name_specifier(callee[0]).into(scope));
        qualified = true;
    }
    owned_array<SyntaxElement> written;
    owned_array<bool> expansion;
    if (id.is_token()) {
        if (!qualified || tokens[id.token()].kind != token_kind::identifier)
            return analysis_result::well_formed;
        name = id.token();
    } else if (id.is(syntax_kind::simple_template_id)) {
        if (!id.simple_template_id().template_name())
            return analysis_result::well_formed;
        name = id[0].token();
        VTRY(r, written_arguments_of(id, written, expansion));
    } else if (qualified && id.operator_function_id()) {
        /* [namespace.qual]: N::operator@(args), operator functions and
           templates of a namespace (abseil's
           detect_specialization::operator<<) */
        name_operator_function(id.operator_function_id());
        name = id.operator_function_id().operator_keyword().token();
    } else if (id.is(syntax_kind::template_id) && id.size() >= 3 &&
               id[0].operator_function_id() && !qualified) {
        /* [temp.names]/1: operator-function-id < template-argument-list >,
           looked up by the operator's name */
        name_operator_function(id[0].operator_function_id());
        name = id[0].operator_function_id().operator_keyword().token();
        VTRY(r, written_arguments_of(id, written, expansion));
    } else {
        return analysis_result::well_formed;
    }
    lookup_result x;
    bool member = qualified && !is_namespace(scope.entity);
    if (qualified)
        x = lookup_qualified(scope.entity, tokens.identifier(name),
                             lookup_filter::any);
    else
        x = lookup_unqualified(tokens.identifier(name), lookup_filter::any);
    function_template = function_template_of(x.unknown_entity, member);
    /* a static member template of the enclosing class named without its
       class (Highway's &CallClosure<Closure>) */
    if (!qualified && !function_template && x.unknown_entity) {
        entity_index of = entity_table[x.unknown_entity].enclosing;
        if (of && entity_table[of].kind == entity_kind::class_type) {
            template_ref found = function_template_of(x.unknown_entity, true);
            if (found && !entity_table[function_templates[found].entity]
                              .nonstatic_member)
                function_template = found;
        }
    }
    if (member && function_template &&
        entity_table[function_templates[function_template].entity]
            .nonstatic_member)
        /* [class.mfct.non-static]/3: C::f(args) names a non-static member
           function, called on (*this) (or an error outside one) */
        return not_supported_because(
            id.index(), "class.mfct.non-static",
            "a qualified call of a non-static member function template");
    if (!function_template) {
        /* [temp.names]/2 (P0846R0, C++20): an unqualified name that lookup
           found nothing for, followed by <, names the function templates
           that argument-dependent lookup finds: the call does that
           (template_call, function_template 0) */
        if (adl_template_calls && !qualified && !written.empty() && !x.entity &&
            !x.unknown_entity && !x.unknown && !x.ambiguous &&
            tokens.files.behavior.has(
                language_feature::function_names_before_less)) {
            overloaded_written.clear();
            overloaded_written_expansion.clear();
            for (SyntaxElement a : written)
                overloaded_written.append(a);
            for (bool x3 : expansion)
                overloaded_written_expansion.append(x3);
            overloaded_written_at = id.index();
            adl_template_found = true;
            return analysis_result::well_formed;
        }
        /* [temp.variable]: a variable template's specialization called
           (LLVM's CastTo<T>(x), a function object): an ordinary postfix
           call of the template-id's value */
        if (x.unknown_entity && !x.entity && !x.ambiguous &&
            variable_template_of(x.unknown_entity))
            return analysis_result::well_formed;
        /* a template-id of no function template analysis knows: what it
           was before */
        if (!written.empty() || !qualified) {
            analysis_result refused = not_supported(id.index(), "temp.names");
            template_name_detail(name, x, x.entity);
            return refused;
        }
        return analysis_result::well_formed;
    }
    if (!written.empty()) {
        /* explicit template arguments for each of several templates
           ([temp.over]/1's "checking of any explicit template
           arguments"): not analysed */
        owned_array<template_ref> group;
        function_template_overloads(function_templates[function_template].name,
                                    group);
        /* [namespace.udir]/6: and those of the namespaces a using-directive
           nominates (LLVM's static encodeCrel<Is64>(ArrayRef) beside
           ELF::encodeCrel<Is64, RelocsTy, F> under using namespace
           llvm::ELF): each takes the explicit arguments */
        if (!qualified && group.size() == 1) {
            owned_array<entity_index> declared;
            size_t uses_before = name_uses.size();
            {
                scoped_value<owned_array<entity_index> *> collecting(
                    collected_names, &declared);
                lookup_unqualified(tokens.identifier(name), lookup_filter::any);
            }
            name_uses.resize(uses_before);
            for (entity_index held : declared) {
                owned_array<template_ref> extra;
                function_template_overloads(held, extra);
                for (template_ref g : extra)
                    if (g != group[0])
                        group.append(g);
            }
        }
        if (group.size() > 1) {
            overloaded_written.clear();
            overloaded_written_expansion.clear();
            for (SyntaxElement a : written)
                overloaded_written.append(a);
            for (bool x3 : expansion)
                overloaded_written_expansion.append(x3);
            overloaded_written_at = id.index();
            return analysis_result::well_formed;
        }
        /* [basic.lookup.argdep]/4: argument-dependent lookup may add
           templates of the name (std::holds_alternative<T>(v) beside
           gmock's own holds_alternative<T>()), which take the explicit
           arguments too (template_call, where there is more than one);
           a call's callee only, not parenthesized ([basic.lookup.argdep]/1) */
        if (adl_template_calls && !qualified) {
            overloaded_written.clear();
            overloaded_written_expansion.clear();
            for (SyntaxElement a : written)
                overloaded_written.append(a);
            for (bool x3 : expansion)
                overloaded_written_expansion.append(x3);
            overloaded_written_at = id.index();
        }
    }
    return explicit_function_arguments(id, function_template, written,
                                       expansion, specified);
}

/* [temp.arg.explicit]: the template arguments written for function template
   ft, one by one, those not written left to deduction */
analysis_result semantic_analysis::explicit_function_arguments(
    SyntaxElement id, template_ref ft,
    const owned_array<SyntaxElement> &written,
    const owned_array<bool> &expansion,
    owned_array<template_argument> &specified)
{
    /* [temp.arg.explicit]/6: "The template argument list shall not
       specify more template-arguments than there are corresponding
       template-parameters" (clang: no candidate) */
    for (size_t w = 0; w < written.size(); w++) {
        SyntaxElement a = written[w];
        /* [temp.variadic]/5: a pack expansion's pattern, once per element
           of the packs it names ([temp.arg.explicit]/9: the elements
           specify the trailing pack's first ones); a template's own pack
           expansion is not analysed */
        uint32_t times = 1;
        if (expansion[w]) {
            token_index first = first_token(a);
            token_index end = first + 1;
            if (!a.is_token())
                end = a.end_token();
            if (end > first + 1 && SyntaxElement::from_token(end - 1).is(
                                       preprocessing_op_or_punc::ELLIPSIS))
                end--;
            if (!expansion_count(first, end, times))
                return not_supported_because(
                    id.index(), "temp.variadic",
                    "an explicit argument pack expansion of undetermined "
                    "length");
        }
        for (uint32_t k = 0; k < times; k++) {
            uint32_t position = explicit_argument_position(
                ft, static_cast<uint32_t>(specified.size()));
            if (position == UINT32_MAX)
                return not_supported_because(
                    id.index(), "temp.arg.explicit",
                    "an explicit template argument with no matching parameter");
            template_argument x2;
            analysis_result r = analysis_result::well_formed;
            {
                expansion_scope scope2(*this, expansion[w], k, true);
                r = template_argument_for(id.index(), ft, position, a,
                                          specified.data(), x2);
            }
            if (r != analysis_result::well_formed)
                return r;
            specified.append(x2);
        }
    }
    return analysis_result::well_formed;
}

semantic_analysis::substitution_mark
semantic_analysis::mark_substitution() const
{
    substitution_mark m;
    m.messages = diagnostics.messages.size();
    m.errors = diagnostics.error_count;
    m.warnings = diagnostics.warning_count;
    m.fatals = diagnostics.fatal_count;
    m.expressions = expressions.size();
    m.uses = name_uses.size();
    m.failures = definition_failures;
    return m;
}

bool semantic_analysis::undo_substitution(const substitution_mark &m)
{
    /* (a definition instantiated on the way failed, or a fatal error:
       not the substitution's own failure) */
    if (m.failures != definition_failures ||
        diagnostics.fatal_count != m.fatals)
        return false;
    diagnostics.messages.resize(m.messages);
    diagnostics.error_count = m.errors;
    diagnostics.warning_count = m.warnings;
    expressions.resize(m.expressions);
    name_uses.resize(m.uses);
    return true;
}

/* [temp.arg.explicit]/9: the template parameter explicit template
   argument i of function template ft is for, those from a trailing
   pack's position on that pack's; UINT32_MAX for one too many (/6) */
uint32_t semantic_analysis::explicit_argument_position(template_ref ft,
                                                       uint32_t i) const
{
    const function_template &f = function_templates[ft];
    /* the first template parameter pack, wherever it is: explicit arguments from
       its position on are its elements */
    for (uint32_t k = 0; k < f.parameter_count; k++)
        if (template_parameter_is_pack(f.first_parameter + k)) {
            if (i >= k)
                return k;
            return i;
        }
    if (i >= f.parameter_count)
        return UINT32_MAX;
    return i;
}

/*
 * [temp.over]/1: "For each function template, if the argument deduction
 * and checking succeeds, the template-arguments (deduced and/or explicit)
 * are used to synthesize the declaration of a single function template
 * specialization which is added to the candidate functions set to be used
 * in overload resolution."  Each candidate's declaration is instantiated
 * ([temp.inst]/5: not its definition, which only the one chosen needs);
 * with first_arguments, where each one's arguments start in all.  A call
 * of a template's name and an operator expression ([over.match.oper]/3)
 * both form them here.
 */
analysis_result semantic_analysis::template_candidates(
    SyntaxRef n, const owned_array<template_ref> &group,
    checked_span<const expression_meaning> meanings,
    owned_array<overload_candidate> &candidates,
    optional<owned_array<uint32_t> &> first_arguments,
    optional<owned_array<template_argument> &> all,
    optional<const owned_array<SyntaxElement> &> written, SyntaxRef written_at,
    optional<const owned_array<template_argument> &> specified,
    optional<const owned_array<bool> &> written_expansion,
    optional<const qualified_type &> target_function)
{
    for (template_ref number : group) {
        const template_ref g = number;
        /* the explicit template arguments ([temp.arg.explicit]), if given */
        owned_array<template_argument> d;
        if (specified)
            for (const template_argument &a : specified.value())
                d.append(a);
        bool failed = false;
        /* [temp.deduct]/8: an invalid type or expression in the
           immediate context of the declaration (or of a default
           template-argument) substituted is no candidate, and no
           diagnostic: what substitution issued is taken back */
        substitution_mark mark = mark_substitution();
        substituting++;
        analysis_result r = analysis_result::well_formed;
        /* [temp.arg.explicit]/2-6: the explicit template-arguments,
           checked against this template's parameters; more than it has,
           or one of another kind, is no candidate ([temp.deduct]/2) */
        if (written) {
            for (size_t i = 0; !failed && i < written.value().size(); i++) {
                SyntaxElement a = written.value()[i];
                bool is_exp = written_expansion && written_expansion.value()[i];
                uint32_t times = 1;
                if (is_exp) {
                    token_index first = first_token(a);
                    token_index end = first + 1;
                    if (!a.is_token())
                        end = a.end_token();
                    if (end > first + 1 &&
                        SyntaxElement::from_token(end - 1).is(
                            preprocessing_op_or_punc::ELLIPSIS))
                        end--;
                    if (!expansion_count(first, end, times)) {
                        r = not_supported_because(
                            written_at, "temp.variadic",
                            "an explicit argument pack expansion of "
                            "undetermined length");
                        break;
                    }
                }
                for (uint32_t k = 0; !failed && k < times; k++) {
                    uint32_t position = explicit_argument_position(
                        g, static_cast<uint32_t>(d.size()));
                    if (position == UINT32_MAX) {
                        failed = true;
                        break;
                    }
                    entity_index p = template_parameter_entities
                        [function_templates[g].first_parameter + position];
                    bool type_parameter =
                        entity_table[p].kind == entity_kind::typedef_name;
                    if (entity_table[p].kind != entity_kind::template_entity &&
                        type_parameter != a.is(syntax_kind::type_id)) {
                        failed = true;
                        break;
                    }
                    template_argument x;
                    {
                        expansion_scope scope(*this, is_exp, k, true);
                        r = template_argument_for(written_at, g, position, a,
                                                  d.data(), x);
                    }
                    if (r != analysis_result::well_formed)
                        break;
                    d.append(x);
                }
                if (r != analysis_result::well_formed)
                    break;
            }
        }
        bool value_use =
            target_function &&
            type_table[target_function.value().unqualified()].kind ==
                type_kind::none;
        if (r == analysis_result::well_formed && !failed) {
            if (value_use) {
                r = arguments_without_deduction(n, g, d, failed);
            } else if (target_function) {
                /* [temp.deduct.funcaddr]/1 */
                owned_array<template_argument> given;
                for (const template_argument &a : d)
                    given.append(a);
                r = deduce_from_function_type(n, g, target_function.value(), d,
                                              failed, given);
            } else {
                r = deduce_from_call(n, g, meanings, d, failed);
            }
        }
        entity_index e = 0;
        const struct function_template ft = function_templates[g];
        if (r == analysis_result::well_formed && !failed) {
            scoped_value<bool> collecting(collecting_candidates,
                                          !target_function);
            unevaluated++;
            r = instantiate(n, ft.entity, d.data(),
                            static_cast<uint32_t>(d.size()), e);
            unevaluated--;
        }
        if (r == analysis_result::well_formed && !failed && target_function &&
            !value_use) {
            /* [over.over]/3: selected when the specialization's type is
               the target's, after the [conv.fctptr] conversion */
            qualified_type t = entity_table[e].type;
            bool compatible = type_table[t.unqualified()].non_throwing &&
                              differ_in_exceptions(t, target_function.value());
            if (t.unqualified() != target_function.value().unqualified() &&
                !compatible)
                failed = true;
        }
        substituting--;
        if (r == analysis_result::ill_formed && undo_substitution(mark))
            continue;
        if (r != analysis_result::well_formed)
            return r;
        if (failed)
            continue;
        overload_candidate c;
        c.function = e;
        c.type = entity_table[e].type;
        c.template_index = g;
        candidates.append(c);
        if (first_arguments) {
            first_arguments.value().append(
                static_cast<uint32_t>(all.value().size()));
            for (const template_argument &x : d)
                all.value().append(x);
        }
    }
    return analysis_result::well_formed;
}

analysis_result
semantic_analysis::braced_deduction_elements(SyntaxElement list,
                                             expression_meaning &m)
{
    owned_array<SyntaxElement> clauses;
    owned_array<uint32_t> packs;
    designation_set designations;
    VTRY(gathered, list_clauses(list, clauses, packs, designations));
    if (designations.any)
        return analysis_result::well_formed;
    owned_array<expression_meaning> found;
    for (size_t i = 0; i < clauses.size(); i++) {
        SyntaxElement c = clauses[i];
        expression_meaning e;
        if (packs[i] != no_expansion) {
            /* [temp.variadic]/5: an element for each of the packs'
               arguments ([temp.deduct.call]/1 deduces from each) */
            uint32_t count = 0;
            token_index end = first_token(c) + 1;
            if (!c.is_token())
                end = c.end_token();
            if (c.is(syntax_kind::braced_init_list) ||
                !expansion_count(first_token(c), end, count))
                return analysis_result::well_formed;
            for (uint32_t k = 0; k < count; k++) {
                expression_meaning element;
                size_t uses_before = name_uses.size();
                VTRY(r, expansion_element_expression(c, k, element));
                if (!element.node || element.overload_name) {
                    name_uses.resize(uses_before);
                    return analysis_result::well_formed;
                }
                found.append(element);
            }
            continue;
        }
        if (c.is(syntax_kind::braced_init_list)) {
            /* an element of no node and no type: a nested list */
            found.append(e);
            continue;
        }
        size_t uses_before = name_uses.size();
        VTRY(r, passed_expression(c, e));
        if (!e.node || e.overload_name) {
            name_uses.resize(uses_before);
            return analysis_result::well_formed;
        }
        found.append(e);
    }
    m.braced_known = true;
    m.braced_first = static_cast<uint32_t>(braced_elements.size());
    m.braced_count = static_cast<uint32_t>(found.size());
    for (const expression_meaning &e : found)
        braced_elements.append(e);
    return analysis_result::well_formed;
}

analysis_result semantic_analysis::template_call(
    SyntaxRef n, token_index name, template_ref function_template,
    owned_array<template_argument> &specified, bool qualified,
    const owned_array<SyntaxElement> &arguments,
    owned_array<expression_meaning> &early, expression_meaning &f)
{
    /* [temp.names]/2 (P0846R0): a name that lookup found nothing for,
       before <, is a template-name: its function templates are those
       argument-dependent lookup finds (function_template is 0) */
    bool adl_only = !function_template;
    owned_array<SyntaxElement> written;
    owned_array<bool> written_expansion;
    SyntaxRef written_at = overloaded_written_at;
    for (SyntaxElement a : overloaded_written)
        written.append(a);
    for (bool x : overloaded_written_expansion)
        written_expansion.append(x);
    overloaded_written.clear();
    overloaded_written_expansion.clear();
    overloaded_written_at = 0;
    /* the caller's, taken before the arguments are analysed */
    owned_array<entity_index> directed;
    for (entity_index d : using_directive_functions)
        directed.append(d);
    using_directive_functions.clear();
    owned_array<qualified_type> types;
    /* (arguments analysed already: a pack expansion's, call) */
    bool given = !early.empty();
    for (const expression_meaning &e : early) {
        if (e.overload_name)
            return not_supported_because(n, "temp.deduct.call",
                                         "an overloaded function as an "
                                         "argument analysed before the call "
                                         "(pack expansion)");
        types.append(e.type);
    }
    for (SyntaxElement a : arguments) {
        if (given)
            break;
        expression_meaning e;
        if (a.is(syntax_kind::braced_init_list)) {
            /* [temp.deduct.call]/1: a braced-init-list is a non-deduced
               context for a parameter that is not std::initializer_list
               or an array: no type, no node (deduce_from_call skips it);
               the list initializes the parameter after deduction */
            VTRY(r, braced_deduction_elements(a, e));
            types.append(e.type);
            early.append(e);
            continue;
        }
        /* [temp.deduct.call]/6: "When P is a function type, function
           pointer type, or pointer-to-member-function type: If the argument
           is an overload set containing one or more function templates, the
           parameter is treated as a non-deduced context.  If the argument
           is an overload set (not containing function templates), trial
           argument deduction is attempted using each of the members of the
           set": not analysed */
        if (overload_set_operand(a, e)) {
            types.append(e.type);
            early.append(e);
            continue;
        }
        size_t uses_before = name_uses.size();
        VTRY(r, passed_expression(a, e));
        /* (a function's name whose other declarations analysis did not
           follow may be such a set too) */
        if (e.entity && entity_table[e.entity].kind == entity_kind::function &&
            entity_table[e.entity].details().next_overload) {
            name_uses.resize(uses_before);
            return not_supported_because(
                n, "temp.deduct.call", "an overloaded function as an argument");
        }
        types.append(e.type);
        early.append(e);
    }
    /* [basic.lookup.argdep]/1: for an unqualified name only */
    owned_array<entity_index> others;
    owned_array<entity_index> adl_templates;
    entity_index known_name{};
    if (!adl_only)
        known_name = function_templates[function_template].name;
    if (!qualified &&
        (!argument_dependent_lookup(tokens.identifier(name), types, others,
                                    known_name, adl_templates)))
        return not_supported_because(
            n, "basic.lookup.argdep",
            "argument-dependent lookup for a template call that failed");
    owned_array<template_argument> &deduced = specified;
    const expression_meaning *meanings = nullptr;
    if (!early.empty())
        meanings = &early[0];
    owned_array<template_ref> group;
    if (!adl_only)
        function_template_overloads(function_templates[function_template].name,
                                    group);
    for (entity_index held : adl_templates) {
        owned_array<template_ref> extra;
        function_template_overloads(held, extra);
        for (template_ref g : extra) {
            bool present = false;
            for (template_ref existing : group)
                if (function_templates[existing].entity ==
                    function_templates[g].entity)
                    present = true;
            if (!present)
                group.append(g);
        }
    }
    /* [namespace.udir]/6: the templates of the name that a using-directive's
       namespace (an unnamed one's, beside the one lookup found first) has
       are overloads with it */
    if (!qualified) {
        owned_array<entity_index> declared;
        size_t uses_before = name_uses.size();
        {
            scoped_value<owned_array<entity_index> *> collecting(
                collected_names, &declared);
            lookup_unqualified(tokens.identifier(name), lookup_filter::any);
        }
        name_uses.resize(uses_before);
        for (entity_index held : declared) {
            owned_array<template_ref> extra;
            function_template_overloads(held, extra);
            for (template_ref g : extra) {
                bool present = false;
                for (template_ref existing : group)
                    if (function_templates[existing].entity ==
                        function_templates[g].entity)
                        present = true;
                if (!present)
                    group.append(g);
            }
        }
    }
    owned_array<entity_index> associated_classes, associated_spaces;
    if (!qualified &&
        !associated_namespaces(types, associated_classes, associated_spaces))
        return not_supported_because(n, "basic.lookup.argdep",
                                     "associated namespaces of the arguments "
                                     "that could not be determined");
    owned_array<template_ref> visible;
    for (template_ref candidate : group) {
        const struct function_template &entry = function_templates[candidate];
        bool found = !entry.hidden_friend;
        if (!qualified && entry.hidden_friend)
            for (entity_index cls : associated_classes)
                if (cls == entry.friend_class)
                    found = true;
        if (found)
            visible.append(candidate);
    }
    group = static_cast<owned_array<template_ref> &&>(visible);
    /* the name's non-template functions, candidates unless the name is a
       template-id's ([temp.arg.explicit]: only templates take template
       arguments) */
    owned_array<entity_index> functions;
    bool template_id =
        tokens[name + 1].kind == token_kind::operator_or_punctuator &&
        preprocessing_op_or_punc_primary(tokens[name + 1].op_or_punc) ==
            preprocessing_op_or_punc::LESS;
    /* (the token after operator is the operator's own, operator<: a
       template-id only where written arguments follow it) */
    {
        size_t length = 0;
        const char *spelled = identifier_text(tokens.identifier(name), &length);
        /* (operator_identifier: "operator" and a space or the operator's
           characters; operator_new_impl is a plain identifier) */
        bool operator_name = length > 8 && memcmp(spelled, "operator", 8) == 0;
        if (operator_name) {
            char next = spelled[8];
            operator_name =
                !(next == '_' || (next >= 'a' && next <= 'z') ||
                  (next >= 'A' && next <= 'Z') || (next >= '0' && next <= '9'));
        }
        /* [over.oper]/1: allocation and deallocation functions are not
           bound by /6 (LLVM's template operator new(size_t,
           BumpPtrAllocatorImpl &) beside libc++'s ::operator new(n)) */
        if (operator_name) {
            uint32_t at = 8;
            while (at < length && spelled[at] == ' ')
                at++;
            if ((length - at >= 3 && memcmp(spelled + at, "new", 3) == 0) ||
                (length - at >= 6 && memcmp(spelled + at, "delete", 6) == 0))
                operator_name = false;
        }
        if (operator_name) {
            template_id = static_cast<bool>(written_at);
            /* [over.oper]/6: an operator function shall have a parameter of
               class or enumeration type; of a specialization that has none
               (clang: substitution failure at the use) not analysed */
            bool user_defined = false;
            for (const expression_meaning &e : early) {
                type_index t = referenced_type(e.type).unqualified();
                user_defined |= type_table[t].kind == type_kind::class_type ||
                                type_table[t].kind == type_kind::enumeration;
            }
            if (!user_defined)
                return not_supported_because(n, "over.oper",
                                             "an operator template with no "
                                             "class or enumeration argument");
        }
    }
    if (!template_id && !adl_only)
        inline_set_functions(function_templates[function_template].name,
                             functions);
    /* [basic.lookup.argdep]/4: the lookup in an associated namespace takes
       "(possibly overloaded) functions and function templates": the
       functions declared beside a template found there too */
    if (!template_id)
        for (entity_index held : adl_templates)
            inline_set_functions(held, functions);
    /* [namespace.udir]/6: those of the other namespaces unqualified lookup
       found */
    if (!template_id)
        for (entity_index d : directed)
            for (entity_index overload : overloads_of(d))
                others.append(overload);
    /* ([namespace.udir]/6: where lookup found the template first, those
       of a using-directive's namespace, an unnamed one's, are overloads
       with it) */
    if (!template_id && !qualified && directed.empty()) {
        owned_array<entity_index> declared;
        size_t uses_before = name_uses.size();
        {
            scoped_value<owned_array<entity_index> *> collecting(
                collected_names, &declared);
            lookup_unqualified(tokens.identifier(name), lookup_filter::any);
        }
        name_uses.resize(uses_before);
        for (entity_index d : declared) {
            if (entity_table[d].kind == entity_kind::function &&
                is_namespace(entity_table[d].enclosing))
                others.append(d);
            /* a namespace that declares templates of the name has them
               under a held name: the functions beside them too
               (LLVM's llvm::unwrap and llvm::object::unwrap) */
            else if (entity_table[d].held_by_template)
                inline_set_functions(d, functions);
        }
    }
    /* [basic.lookup.argdep]/3: the non-template functions argument-dependent
       lookup found are candidates too, every overload of each */
    if (!template_id)
        for (entity_index head : others) {
            owned_array<entity_index> overloads;
            overload_set(head, overloads);
            for (entity_index e : overloads) {
                bool present = false;
                for (entity_index g : functions)
                    if (g == e)
                        present = true;
                if (!present)
                    functions.append(e);
            }
        }
    entity_index specialization = 0;
    if (group.empty() && functions.empty())
        return ill_formed_at_token(name, "use of an undeclared identifier",
                                   "basic.lookup.unqual");
    if (!group.empty())
        function_template = group[0];
    if (group.size() > 1 || !functions.empty() || adl_only) {
        /* [temp.over]/1: template_candidates */
        owned_array<overload_candidate> candidates;
        owned_array<uint32_t> first_arguments;
        owned_array<template_argument> all;
        function_candidates(functions, false, candidates, first_arguments);
        optional<const owned_array<SyntaxElement> &> given_written;
        optional<const owned_array<bool> &> given_expansion;
        if (written_at) {
            given_written = written;
            given_expansion = written_expansion;
        }
        VTRY(added,
             template_candidates(n, group, {meanings, early.size()}, candidates,
                                 first_arguments, all, given_written,
                                 written_at, none_value, given_expansion));
        if (candidates.empty()) {
            /* [temp.deduct]/8: no viable candidate in an immediate context
               is a substitution failure */
            if (substituting)
                return analysis_result::ill_formed;
            /* (deduction failed for each: no viable function, which
               [impl.clang] clang reports with each template's reason) */
            return not_supported_because(
                n, "temp.over",
                "a call where deduction left no candidate template");
        }
        optional<const owned_array<SyntaxElement> &> call_written;
        if (!given && arguments.size() == early.size())
            call_written = arguments;
        size_t chosen = 0;
        VTRY(r, best_viable_function(n, candidates, none_value, early, chosen,
                                     none_value, true, call_written));
        if (!candidates[chosen].template_index) {
            /* a non-template function: [dcl.fct.def.delete]/2 "If a
               function is overloaded, it is referenced only if the
               function is selected by overload resolution." */
            entity_index c = candidates[chosen].function;
            VTRY_SET(r, deleted_use(name, c));
            r = with_value(overloaded_callee, name,
                           [&] { return named_entity(name, c, f); });
            return r;
        }
        const struct function_template ft =
            function_templates[candidates[chosen].template_index];
        VTRY_SET(r, instantiate(n, ft.entity, &all[first_arguments[chosen]],
                                ft.parameter_count, specialization));
    } else {
        /* [temp.deduct]/8: in an immediate context, a deduction that fails
           is a substitution failure */
        bool failed = false;
        uint32_t constraint_failures = deduction_constraint_failures;
        uint32_t mismatches = deduction_value_type_mismatches;
        uint32_t argument_failures = deduction_argument_failures;
        VTRY(r, deduce_from_call(n, function_template, {meanings, early.size()},
                                 deduced, failed));
        /* [over.match]/3: the only candidate's deduction failed by an
           argument that does not convert to its non-dependent parameter */
        if (failed && !substituting &&
            deduction_argument_failures != argument_failures)
            return ill_formed(n,
                              "overload resolution fails when there is no "
                              "viable function, and the invocation is "
                              "ill-formed",
                              "over.match.viable");
        if (failed && !substituting &&
            deduction_value_type_mismatches != mismatches)
            return ill_formed(n,
                              "the type of a non-type template argument "
                              "differs from its parameter's, so deduction "
                              "fails",
                              "temp.deduct.type");
        if (failed && !substituting &&
            deduction_constraint_failures != constraint_failures)
            /* [temp.constr.decl], [over.match.viable]/3: the only
               candidate is not viable */
            return ill_formed(n,
                              "the deduced template arguments of the only "
                              "candidate do not satisfy its constraints",
                              "over.match.viable");
        /* [temp.over]/1: the only candidate is no function; [over.match]/3's
           no viable function */
        /* ([temp.deduct.call]/4.2: a function type argument may deduce a
           noexcept-specifier of the parameter's, which is not analysed) */
        bool function_argument = false;
        for (const expression_meaning &e : early) {
            type_index t = referenced_type(e.type).unqualified();
            while (type_table[t].kind == type_kind::pointer)
                t = type_table[t].operand.unqualified();
            function_argument |= type_table[t].kind == type_kind::function;
            /* ([ext:clang_bit_int]: the bound of a parameter's _BitInt(N)
               is not deduced) */
            function_argument |= type_table[t].kind == type_kind::bit_int;
        }
        /* (explicit arguments extending a pack, and template template
           parameters matching variadic templates, [temp.arg.explicit]/9
           and [temp.arg.template]/4, deduce more than the analysis does) */
        const struct function_template &single =
            function_templates[function_template];
        for (uint32_t i = 0; i < single.parameter_count; i++) {
            template_parameter_parts form;
            if (template_parameter_form(
                    template_parameter_nodes[single.first_parameter + i],
                    form) &&
                form.template_template)
                function_argument = true;
        }
        if (!deduced.empty())
            function_argument = true;
        if (failed && !substituting && function_argument)
            return not_supported_because(
                n, "temp.deduct.call",
                "a deduction failure of the only candidate, with a function "
                "argument");
        if (failed && !substituting)
            return ill_formed(n,
                              "no viable function: template argument "
                              "deduction fails for the only candidate",
                              "temp.over");
        if (failed)
            return analysis_result::ill_formed;
        VTRY_SET(r,
                 instantiate(n, function_templates[function_template].entity,
                             &deduced[0], static_cast<uint32_t>(deduced.size()),
                             specialization));
        /* the only template of the name, its definition deleted
           (std::ranges::swap's poison pill) */
        if (substituting && specialization &&
            entity_table[specialization].deleted) {
            VTRY(referred, deleted_use(name, specialization));
        }
    }
    /* [dcl.fct.def.delete]/2: the specialization chosen, in a substitution
       (partial ordering by constraints is not followed everywhere) */
    /* an explicit specialization declared deleted is that function */
    bool written_specialization = false;
    if (specialization && entity_table[specialization].instantiation)
        written_specialization =
            instantiations
                .at_index(entity_table[specialization].instantiation.index())
                .explicit_specialization;
    if (substituting || written_specialization) {
        VTRY(deleted, deleted_use(name, specialization));
    }
    analysis_result r = analysis_result::well_formed;
    /* no claim is made about the name, whose declaration clang finds is
       the template's */
    r = with_value(overloaded_callee, name,
                   [&] { return named_entity(name, specialization, f); });
    return r;
}

/*
 * Whether the call n names its member function by a qualified-id, in
 * parentheses or not: [class.virtual]/16, "Explicit qualification with the
 * scope operator ([expr.prim.id.qual]) suppresses the virtual call
 * mechanism".  Any other callee dispatches, and so does a call with no
 * callee written ([stmt.ranged]/1's range.begin()).
 */
static bool callee_is_qualified(SyntaxRef n)
{
    if (!n.size())
        return false;
    SyntaxElement name = n[0];
    while (!name.is_token()) {
        if (name.is(syntax_kind::primary_expression) && name.size() == 3)
            name = name[1];
        else if (name.is(syntax_kind::postfix_expression) && name.size() >= 3 &&
                 (name[1].is(preprocessing_op_or_punc::DOT,
                             preprocessing_op_or_punc::ARROW)))
            /* (the id-expression after . or ->, past a template keyword) */
            name = name[name.size() - 1];
        else
            return name.is(syntax_kind::qualified_id);
    }
    return false;
}

/*
 * [expr.call]/7: "When a function is called, each parameter is initialized
 * with its corresponding argument."  The call of f, its function chosen.
 */
analysis_result semantic_analysis::call_function(
    SyntaxRef n, token_index at, entity_index f,
    const owned_array<expression_meaning> &arguments, expression_meaning &m)
{
    VTRY(r, deleted_use(at, f));
    const entity &x = entity_table[f];
    expression_meaning callee;
    callee.type = x.type;
    callee.category = value_category::lvalue;
    callee.evaluation = constness::constant;
    callee.entity = f;
    callee.node = expression_node(semantic_kind::entity, callee, at, f.index());
    owned_array<SyntaxElement> syntax;
    for (size_t i = 0; i < arguments.size(); i++)
        syntax.append(SyntaxElement{});
    return call_with(n, callee, x.type, 0, 0, syntax, arguments, m);
}

/* the address node object converted to a pointer to the class of the
   non-static member function member, when that is a base of its class */
analysis_result semantic_analysis::object_to_member_class(token_index at,
                                                          entity_index member,
                                                          uint32_t &object)
{
    if (!object || !entity_table[member].nonstatic_member)
        return analysis_result::well_formed;
    const struct type pointer =
        type_table[semantics[object].type.unqualified()];
    if (pointer.kind != type_kind::pointer)
        return analysis_result::well_formed;
    entity_index from = type_table[pointer.operand.unqualified()].entity;
    entity_index to = entity_table[member].enclosing;
    if (!from || !is_class_entity(from) || from == to || !is_class_entity(to))
        return analysis_result::well_formed;
    expression_meaning m;
    m.type = semantics[object].type;
    m.category = value_category::prvalue;
    m.evaluation = constness::not_constant;
    m.node = object;
    qualified_type type = qualified_type::make(
        type_table.pointer_to(qualified_type::make(
            entity_table[to].type.unqualified(), pointer.operand.cv())),
        cv_none);
    VTRY(r, pointer_to_base(at, from, to, type, m));
    object = m.node;
    return analysis_result::well_formed;
}

analysis_result
semantic_analysis::call_with(SyntaxRef n, expression_meaning &f,
                             qualified_type function_type, uint32_t object,
                             entity_index member,
                             const owned_array<SyntaxElement> &arguments,
                             const owned_array<expression_meaning> &early,
                             expression_meaning &m, bool operator_expression)
{
    analysis_result r = analysis_result::well_formed;
    const struct type function = type_table[function_type.unqualified()];
    size_t count = function.parameter_count;
    owned_array<uint32_t> argument_nodes;
    /* [over.match.viable]/2: "First, to be a viable function, a candidate
       function shall have enough parameters to agree in number with the
       arguments in the list."  [over.match]/3: "If a best viable
       function exists and is unique, overload resolution succeeds ...
       Otherwise overload resolution fails and the invocation is
       ill-formed." */
    entity_index called = member;
    if (!called && f.entity &&
        entity_table[f.entity].kind == entity_kind::function)
        called = f.entity;
    /* a static member function named by an object expression (p->f(x)):
       the comma node of the object and the function's name carries it, with
       its default arguments */
    if (!called && f.node && semantics[f.node].kind == semantic_kind::comma &&
        semantics[f.node].b &&
        semantics[semantics[f.node].b].kind == semantic_kind::entity &&
        semantics[semantics[f.node].b].a &&
        entity_table[semantics[semantics[f.node].b].entity_a()].kind ==
            entity_kind::function)
        called = semantics[semantics[f.node].b].entity_a();
    if (called && entity_table[called].explicit_object &&
        explicit_object_callee != called) {
        /* [over.match.funcs]/4, [ext:clang_later_edition_features] (C++23's class.mfct.non.static/3): an
           explicit object member function is called through an object
           expression: by its name alone it is ill-formed (with a *this
           the implied object argument: not analysed) */
        if (has_this_object())
            return not_supported_because(
                n, "over.call.func",
                "an unqualified call of an explicit object member function");
        return ill_formed(n,
                          "a call to an explicit object member function "
                          "without an object argument",
                          "over.call.func");
    }
    size_t defaults = 0;
    if (called)
        defaults = entity_table[called].details().default_arguments;
    if (called && entity_table[called].unknown_defaults &&
        arguments.size() < count &&
        !(entity_table[called].details().unknown_defaults_through &&
          arguments.size() >=
              entity_table[called].details().unknown_defaults_through))
        return not_supported_because(
            n, "dcl.fct.default",
            "a call needing default arguments that were not analysed");
    if (arguments.size() + defaults < count ||
        (arguments.size() > count && !function.variadic))
        return ill_formed(n,
                          "to be a viable function, a candidate function "
                          "shall have enough parameters to agree in number "
                          "with the arguments in the list",
                          "over.match.viable");
    /* [dcl.fct.def.delete]/2: the only function of its name, deleted (a
       requires-expression's requirement then unsatisfied); one chosen by
       overload resolution is checked there */
    if (called && entity_table[called].kind == entity_kind::function &&
        entity_table[called].deleted && !entity_table[called].instantiation &&
        (substituting || function_state.active)) {
        VTRY(referred, deleted_use(n.first_token(), called));
    }
    /* [expr.call]/7: "When a function is called, the type of any parameter
       shall not be a class type that is either incomplete or abstract." */
    for (size_t i = 0; i < count; i++) {
        /* (an unevaluated operand calls nothing) */
        qualified_type p =
            type_table.parameters(function_type.unqualified())[i];
        if (!unevaluated && is_class_type(p) && !require_complete(p))
            return ill_formed(n,
                              "when a function is called, the type of any "
                              "parameter shall not be a class type that is "
                              "incomplete",
                              "expr.call");
    }
    for (size_t i = 0; i < arguments.size(); i++) {
        SyntaxElement a = arguments[i];
        initialized_value value;
        if (i < count) {
            /* [expr.call]/7: "When a function is called, each parameter is
               initialized with its corresponding argument." ([dcl.init]/15:
               copy-initialization) */
            qualified_type parameter =
                type_table.parameters(function_type.unqualified())[i];
            if (a.is(syntax_kind::braced_init_list)) {
                r = list_initialization(a, parameter, false, value);
            } else {
                expression_meaning e;
                if (i < early.size() && early[i].node)
                    e = early[i];
                else
                    /* [over.over]/1: "a parameter of a function" */
                    r = passed_target_expression(a, parameter, e);
                /* an argument that is one token is reported at the call */
                SyntaxRef at = n;
                if (a.is_node())
                    at = a.index();
                if (r == analysis_result::well_formed)
                    r = initialize_with(at, e, parameter, InitForm::copy)
                            .into(value);
            }
            if (r != analysis_result::well_formed)
                return r;
            argument_nodes.append(value.node);
            continue;
        }
        /* [expr.call]/12: "The lvalue-to-rvalue, array-to-pointer, and
           function-to-pointer standard conversions are performed on the
           argument expression. ... After these conversions, if the argument
           does not have arithmetic, enumeration, pointer, pointer-to-member,
           or class type, the program is ill-formed." */
        if (a.is(syntax_kind::braced_init_list))
            return not_supported_because(
                n, "expr.call", "a braced list passed for an ellipsis");
        expression_meaning e;
        if (i < early.size() && early[i].node)
            e = early[i];
        else
            r = passed_expression(a, e);
        if (r == analysis_result::well_formed)
            VTRY_SET(r, operand_value(node_of(a), e));
        /* [ext:gnu_library_builtins] a type-generic builtin of the C
           front end (__builtin_isfinite, ...) takes its argument as it
           is, as clang's custom type checking does: no promotion */
        if (called &&
            entity_table[called].gnu_flags.has(GnuFlag::compiler_builtin)) {
            argument_nodes.append(e.node);
            continue;
        }
        VTRY(passed, ellipsis_argument(n, e, called));
        argument_nodes.append(e.node);
    }
    /* [expr.call]/7: "If there is no corresponding argument, the default
       argument for the parameter is used." ([dcl.fct.default]/9: evaluated
       at each call) */
    for (size_t i = arguments.size(); i < count; i++) {
        uint32_t used = default_argument_nodes
            [entity_table[called].details().first_default + i];
        default_argument_used(used);
        argument_nodes.append(bind_call_site(used, n.first_token()));
    }
    if (called && bit_count_builtin(called)) {
        VTRY_SET(r, bit_count_arguments(n, called, argument_nodes));
    }
    /* [expr.call]/14: "A function call is an lvalue if the result type is
       an lvalue reference type or an rvalue reference to function type, an
       xvalue if the result type is an rvalue reference to object type, and
       a prvalue otherwise." */
    m = expression_meaning();
    qualified_type result_type = function.operand;
    /* [expr.call]/7 with [basic.def.odr]/12: a call whose result is a
       prvalue of class type needs the class complete (a prvalue of
       incomplete type is ill-formed, [basic.lval]/9); an unevaluated
       operand calls nothing (decltype's is excepted, [dcl.type.decltype]/2) */
    if (!unevaluated && is_class_type(result_type) &&
        !require_complete(result_type))
        return ill_formed(n,
                          "a function call of class type requires the class "
                          "to be complete",
                          "expr.call");
    /* [ext:gnu_library_builtins] the call's type is by its arguments */
    if (called && entity_table[called].details().gnu_builtin_row &&
        gnu_builtin_untyped(entity_table[called].details().gnu_builtin_row))
        VTRY_SET(r,
                 atomic_builtin_result(n, called, argument_nodes, result_type));
    call_result(result_type, m);
    /* [expr.const]/5.2: "an invocation of a non-constexpr function"; a
       constexpr function's invocation is the evaluator's
       (evaluate_constant), and a pointer or reference may be to a function
       analysis has no declaration of */
    m.evaluation = constness::unknown;
    /* (a closure's function call operator may be constexpr without the
       specifier: [expr.prim.lambda.closure]/4, evaluate_invocation) */
    if (called && !entity_table[called].constexpr_ &&
        !(entity_table[called].enclosing &&
          entity_table[entity_table[called].enclosing].details().lambda) &&
        !(entity_table[called].details().gnu_builtin_row &&
          gnu_builtin_at(entity_table[called].details().gnu_builtin_row).fold !=
              builtin_fold::none) &&
        /* (the evaluator answers __builtin_is_constant_evaluated) */
        !entity_table[called].gnu_flags.has(GnuFlag::is_constant_evaluated))
        m.evaluation = constness::not_constant;
    /* a constexpr member function's invocation is the evaluator's */
    if (called && entity_table[called].constexpr_) {
        m.evaluation = constness::unknown;
        constexpr_calls++;
    }
    uint32_t callee = f.node;
    /* [over.match]/3, [basic.def.odr]/8: the function overload resolution
       chose is the one called, and needed; the name's node was made for
       the first of the set and names the chosen one only since (a static
       member function's overload declared after the first) */
    if (called && !unevaluated &&
        entity_table[called].kind == entity_kind::function) {
        /* ([temp.inst]/1: a postponed body ill-formed for these arguments
           is this declaration's error, instantiate_pending, as for a
           function named by its node, expression_node) */
        if (!instantiation_depth &&
            !entity_table[called].details().member_needed_by)
            entity_table[called].set(&entity_details::member_needed_by,
                                     current_declaration);
        mark_needed(called);
    }
    if (member) {
        /* the member function, as an lvalue of its type; the object's
           address is its implicit object argument ([over.match.funcs]/4) */
        expression_meaning named;
        named.type = function_type;
        named.category = value_category::lvalue;
        named.evaluation = constness::constant;
        named.entity = member;
        callee = expression_node(semantic_kind::entity, named, n.first_token(),
                                 member.index());
    }
    /* [class.virtual]/16: "Explicit qualification with the scope operator
       ([expr.prim.id.qual]) suppresses the virtual call mechanism" */
    bool dispatched = false;
    if (member && entity_table[member].virtual_)
        /* [over.match.oper]/2: an operator expression is the call of
           x.operator@(y), a call of an unqualified name */
        dispatched = operator_expression || !callee_is_qualified(n);
    if (called) {
        VTRY(dq,
             diagnose_if_call(n.first_token(), called, argument_nodes.data(),
                              argument_nodes.size()));
    }
    m.node = expression_node(semantic_kind::call, m, n.first_token(), callee,
                             object);
    if (dispatched)
        semantics[m.node].c = 1;
    semantics.set_list(m.node, {argument_nodes.data(), argument_nodes.size()});
    if (called && entity_table[called].immediate)
        return immediate_invocation(n, m);
    return analysis_result::well_formed;
}

/* [expr.call]/12 of the argument m passed for an ellipsis, after the lvalue
   conversions: its type checked and promoted */
analysis_result semantic_analysis::ellipsis_argument(SyntaxRef n,
                                                     expression_meaning &e,
                                                     entity_index called)
{
    promote_enumeration(e);
    fundamental_type passed = fundamental_of(e.type);
    if (passed == fundamental_type::void_)
        return ill_formed(n,
                          "an argument passed for an ellipsis shall have "
                          "arithmetic, enumeration, pointer, "
                          "pointer-to-member, or class type",
                          "expr.call");
    if (passed == fundamental_type::none && !is_pointer(e.type)) {
        /* "or class type" ([expr.call]/12): passing a potentially
           evaluated class type through an ellipsis is
           conditionally-supported with an implementation-defined
           semantics; a trivially copyable class is copied as for a
           parameter of that type (clang's behaviour) */
        const struct type &argument_type = type_table[e.type.unqualified()];
        bool known = false;
        /* (an enumeration left after the promotion of an unscoped one
           is scoped: [conv.prom]/3 does not apply; a pointer to member is "or
           pointer-to-member" of [expr.call]/12; each is passed as
           its own type) */
        if (argument_type.kind == type_kind::enumeration ||
            argument_type.kind == type_kind::pointer_to_member) {
            return analysis_result::well_formed;
        }
        /* (a builtin's own argument checks are its own: clang's builtins
           take no class through the ellipsis) */
        bool builtin_call =
            called && (entity_table[called].gnu_flags &
                       (GnuFlag::compiler_builtin | GnuFlag::library_function));
        /* [expr.call]/12 restricts a "potentially-evaluated argument of
           class type": one in an operand of decltype, sizeof or typeid is
           not passed (googlemock's decltype(StrictnessModifierProbe(
           std::declval<const T &>())) with a mock class) */
        if (unevaluated_operator && !builtin_call &&
            argument_type.kind == type_kind::class_type)
            return analysis_result::well_formed;
        /* [impl.defects] the result of a defaulted comparison of a class
           template's specialization: whether that comparison is deleted
           is known when its definition is analysed, after the use */
        bool deferred_comparison = false;
        if (semantics[e.node].kind == semantic_kind::call &&
            semantics[semantics[e.node].a].kind == semantic_kind::entity) {
            entity_index callee{semantics[semantics[e.node].a].a};
            preprocessing_op_or_punc implemented =
                entity_table[callee].details().implemented;
            deferred_comparison =
                (implemented == preprocessing_op_or_punc::SPACESHIP ||
                 implemented == preprocessing_op_or_punc::EQUAL_EQUAL) &&
                entity_table[entity_table[callee].enclosing].instantiation;
        }
        /* ([expr.call]/7 of C++03: a non-POD class has undefined
           behaviour, clang's error; not decided here) */
        bool before_cxx11 =
            tokens.files.behavior.edition < standard_edition::cplusplus_11;
        if (builtin_call || deferred_comparison || before_cxx11 ||
            argument_type.kind != type_kind::class_type ||
            !class_trivially_copyable(argument_type.entity, known) || !known ||
            !passable_through_ellipsis(argument_type.entity))
            return not_supported_because(
                n, "expr.call", "an ellipsis argument of an unhandled type");
        return analysis_result::well_formed;
    }
    if (passed == fundamental_type::std_nullptr_t) {
        /* "An argument that has type cv std::nullptr_t is converted to
           type void*" */
        qualified_type v = qualified_type::make(
            type_table.fundamental(fundamental_type::void_), cv_none);
        e.type = qualified_type::make(type_table.pointer_to(v), cv_none);
        converted(e, conversion_kind::null_pointer);
    } else if (passed == fundamental_type::float_) {
        /* "If the argument has integral or enumeration type that is
           subject to the integral promotions, or a floating-point type
           that is subject to the floating-point promotion, the value of
           the argument is converted to the promoted type before the
           call." ([conv.fpprom]: float to double) */
        convert_arithmetic(e, fundamental_type::double_);
    } else {
        promote(e);
    }
    return analysis_result::well_formed;
}

/*
 * [expr.const]/13: "An expression or conversion is in an immediate
 * function context if it is potentially evaluated and its innermost
 * non-block scope is a function parameter scope of an immediate function.
 * An expression or conversion is an immediate invocation if it is a
 * potentially-evaluated explicit or implicit invocation of an immediate
 * function and is not in an immediate function context.  An immediate
 * invocation shall be a constant expression."  Its value replaces the
 * call (lowering emits no call, so no definition of the function).
 */
analysis_result semantic_analysis::immediate_invocation(SyntaxRef n,
                                                        expression_meaning &m)
{
    if (unevaluated || immediate_function_context())
        return analysis_result::well_formed;
    constant_value v;
    bool constant = false;
    /* a prvalue of class type: its value as the tree a constant variable's
       initializer is */
    uint32_t data = 0;
    if (m.category == value_category::prvalue &&
        type_table[m.type.unqualified()].kind == type_kind::class_type) {
        constness c =
            evaluate_variable(m.type, m.node, semantics[m.node].at, data);
        /* (not constant by itself may be so in the full-expression that
           reads it, *f().p of an allocation: not decided here) */
        if (c != constness::constant)
            return not_supported_because(
                n, "expr.const",
                "an immediate call of class type that is not evaluated");
        /* (a value with no such tree: the call stays, which the evaluator
           runs again; lowering refuses to emit it) */
        if (data)
            m.node = data;
        return analysis_result::well_formed;
    } else {
        VTRY(r, evaluate_constant(n, m.node, v, constant));
    }
    if (!constant) {
        /* a lambda's function call operator is immediate-escalating
           (P2564R3, a defect report clang applies to every edition): not
           analysed */
        entity_index owner = function_state.function;
        if (owner && entity_table[owner].enclosing &&
            entity_table[entity_table[owner].enclosing].details().lambda)
            return not_supported_because(
                n, "expr.const",
                "an immediate function call in a lambda's member function");
        return ill_formed(n,
                          "an immediate invocation shall be a constant "
                          "expression",
                          "expr.const");
    }
    if (m.category != value_category::prvalue ||
        evaluated_type(m.type) == fundamental_type::none)
        return not_supported_because(
            n, "expr.const",
            "an immediate call that is not a prvalue of fundamental type");
    evaluated_meaning(m, v);
    semantics[m.node].evaluation = m.evaluation;
    semantics[m.node].value = m.value;
    return analysis_result::well_formed;
}

/* [expr.call]/14: the type and value category of a call of a function
   returning result */
void semantic_analysis::call_result(qualified_type result,
                                    expression_meaning &m) const
{
    const struct type record = type_table[result.unqualified()];
    m.type = result;
    m.category = value_category::prvalue;
    if (record.kind == type_kind::lvalue_reference ||
        record.kind == type_kind::rvalue_reference) {
        m.type = record.operand;
        m.category = value_category::lvalue;
        if (record.kind == type_kind::rvalue_reference &&
            type_table[record.operand.unqualified()].kind !=
                type_kind::function)
            m.category = value_category::xvalue;
    }
}

} // namespace cplusplus
