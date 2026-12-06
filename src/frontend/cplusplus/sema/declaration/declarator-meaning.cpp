/*
 * declarator-meaning.cpp: [dcl.meaning] Meaning of declarators, with the
 * subclauses too small for a file of their own: [dcl.ptr], [dcl.ref],
 * [dcl.array] ([dcl.fct] is in parameter-declaration-clause.cpp).  The grammar
 * is in declarator.cpp.
 *
 * [dcl.meaning]/3: "Thus, a declaration of a particular identifier has the
 * form T D where T is of the form attribute-specifier-seq_opt
 * decl-specifier-seq and D is a declarator."  Each form of D is a
 * subclause's "In a declaration T D where D has the form ...": the type D
 * gives its identifier is the one D1 gives it when T has that form's type
 * constructor applied.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

/*
 * [basic.type.qualifier]/3: "Cv-qualifiers applied to an array type attach
 * to the underlying element type"; [dcl.ref]/1: "Cv-qualified references
 * are ill-formed except when the cv-qualifiers are introduced through the
 * use of a typedef-name or decltype-specifier, in which case the
 * cv-qualifiers are ignored"; [dcl.fct]/7: on top of a function type "the
 * cv-qualifiers are ignored".
 */
qualified_type semantic_analysis::add_cv(qualified_type t, Qualifiers cv)
{
    if (!cv)
        return t;
    const struct type record = type_table[t.unqualified()];
    switch (record.kind) {
    case type::Kind::lvalue_reference:
    case type::Kind::rvalue_reference:
    case type::Kind::function:
        return t;
    case type::Kind::array:
        return qualified_type::make(
            array_with_element(record, add_cv(record.operand, cv)), cv_none);
    default:
        return qualified_type::make(t.unqualified(), t.cv() | cv);
    }
}

/*
 * A qualifier after a ptr-operator's * ([dcl.ptr]/1: "the cv-qualifiers
 * apply to the pointer"): const, volatile, [ext:gnu_restrict]'s __restrict
 * (C's restrict, [C11 6.7.3]/2: on a pointer type only) and
 * [ext:clang_nullability]'s keywords, which do not change the type.
 */
analysis_result semantic_analysis::pointer_qualifier(SyntaxRef op,
                                                     token_index t,
                                                     qualified_type &type)
{
    switch (syntax_parser.extension_keyword_of(tokens[t])) {
    case extension_keyword::nullability:
        return analysis_result::well_formed;
    case extension_keyword::restrict:
        /* (GCC's restricted reference: nothing of the type changes) */
        if (type_table[type.unqualified()].kind ==
                type::Kind::lvalue_reference ||
            type_table[type.unqualified()].kind == type::Kind::rvalue_reference)
            return analysis_result::well_formed;
        if (type_table[type.unqualified()].kind != type::Kind::pointer)
            return not_supported_because(
                op, "ext.gnu", "restrict on a type that is no pointer");
        type = add_cv(type, cv_restrict);
        return analysis_result::well_formed;
    case extension_keyword::atomic: {
        /* [ext:clang_atomic] T *_Atomic: the pointer made atomic, as
           _Atomic(T *) (C23 6.7.4.1/3); other cv-qualifiers stay on the
           atomic type.  A repeated qualifier is C's 6.7.3/5 (no effect). */
        type::Kind k = type_table[type.unqualified()].kind;
        if (k == type::Kind::atomic)
            return analysis_result::well_formed;
        if (k != type::Kind::pointer)
            return not_supported_because(
                op, "ext.clang",
                "a nullability or _Atomic qualifier on a non-pointer");
        qualified_type value =
            qualified_type::make(type.unqualified(), cv_none);
        VTRY(r, atomic_value_check(op, value));
        type = qualified_type::make(type_table.atomic_of(value), type.cv());
        return analysis_result::well_formed;
    }
    default:
        break;
    }
    standard_keyword kw = syntax_parser.keyword_of(tokens[t]);
    if (kw == standard_keyword::const_)
        type = add_cv(type, cv_const);
    else if (kw == standard_keyword::volatile_)
        type = add_cv(type, cv_volatile);
    else
        return not_supported_because(
            op, "ext",
            "a pointer qualifier other than const, volatile or an extension");
    return analysis_result::well_formed;
}

type_index semantic_analysis::array_with_element(const struct type &array,
                                                 qualified_type element)
{
    /* [ext:clang_vla] (a variable bound keeps its expression) */
    if (array.variable_bound)
        return type_table.array_of_variable_bound(element,
                                                  array.variable_bound);
    if (array.bound_known)
        return type_table.array_of(element, array.bound);
    return type_table.array_of_unknown_bound_of(element);
}

/* [dcl.ref]/6: "If a typedef-name ... denotes a type TR that is a
   reference to a type T, an attempt to create the type lvalue reference to
   cv TR creates the type lvalue reference to T, while an attempt to create
   the type rvalue reference to cv TR creates the type TR." */
qualified_type semantic_analysis::reference_to(qualified_type type, bool rvalue)
{
    const struct type referred = type_table[type.unqualified()];
    if (referred.kind == type::Kind::lvalue_reference ||
        referred.kind == type::Kind::rvalue_reference) {
        if (!rvalue)
            return qualified_type::make(
                type_table.lvalue_reference_to(referred.operand), cv_none);
        return type;
    }
    if (rvalue)
        return qualified_type::make(type_table.rvalue_reference_to(type),
                                    cv_none);
    return qualified_type::make(type_table.lvalue_reference_to(type), cv_none);
}

/*
 * [dcl.ref]/1: "In a declaration T D where D has either of the forms
 *     & attribute-specifier-seq_opt D1
 *     && attribute-specifier-seq_opt D1
 * ... the type of the identifier of D is derived-declarator-type-list
 * reference to T."
 */
analysis_result semantic_analysis::reference(SyntaxRef at, bool rvalue,
                                             qualified_type &type,
                                             declarator_meaning &m)
{
    const struct type referred = type_table[type.unqualified()];
    if (referred.kind == type::Kind::lvalue_reference ||
        referred.kind == type::Kind::rvalue_reference) {
        /* [dcl.ref]/5: "There shall be no references to references" */
        if (m.reference_made)
            return ill_formed(at, "there shall be no references to references",
                              "dcl.ref");
    }
    /* [dcl.ref]/1: "A declarator that specifies the type "reference to cv
       void" is ill-formed." (in a substitution, a deduction failure:
       [temp.deduct]/11.4) */
    if (referred.kind == type::Kind::fundamental &&
        referred.fundamental == fundamental_type::void_)
        return ill_formed(at,
                          "a declarator that specifies the type \"reference "
                          "to cv void\" is ill-formed",
                          "dcl.ref");
    type = reference_to(type, rvalue);
    m.reference_made = true;
    return analysis_result::well_formed;
}

/*
 *     ptr-operator:
 *         * attribute-specifier-seq_opt cv-qualifier-seq_opt
 *         & attribute-specifier-seq_opt
 *         && attribute-specifier-seq_opt
 *         nested-name-specifier * attribute-specifier-seq_opt cv-qualifier-seq_opt
 *
 * [dcl.ptr]/1: "In a declaration T D where D has the form
 *     * attribute-specifier-seq_opt cv-qualifier-seq_opt D1
 * ... the type of the identifier of D is derived-declarator-type-list
 * cv-qualifier-seq pointer to T."
 */
analysis_result semantic_analysis::pointer_operator(SyntaxRef op,
                                                    qualified_type &type,
                                                    declarator_meaning &m)
{
    using punct = preprocessing_op_or_punc;
    entity_index member_class = 0;
    type_index member_dependent = 0;
    for (auto c : op.elements()) {
        if (c.gnu_attribute_specifier()) {
            /* [ext:gnu_attributes] void *__attribute__((malloc)) f(): the
               attributes after the * appertain to the declaration, as GCC
               takes them (<mm_malloc.h>) */
            VTRY(r, gnu_attribute_specifier(c, m));
            continue;
        }
        if (c.is_attribute())
            return not_supported_because(
                op, "dcl.attr",
                "a standard attribute after a pointer operator");
        if (c.nested_name_specifier()) {
            /* [dcl.mptr]/1: "In a declaration T D where D has the form
                   nested-name-specifier * attribute-specifier-seq_opt
                   cv-qualifier-seq_opt D1
               and the nested-name-specifier denotes a class, ... the type
               of the identifier of D is "derived-declarator-type-list
               cv-qualifier-seq pointer to member of class
               nested-name-specifier of type T"." */
            VTRY_VALUE(scope, nested_name_specifier(c, true, true));
            if (!scope.global && !scope.dependent &&
                (is_namespace(scope.entity) ||
                 entity_table[scope.entity].kind == entity::Kind::enumeration))
                return ill_formed(op,
                                  "the nested-name-specifier of a pointer to "
                                  "member declarator shall denote a class",
                                  "dcl.mptr");
            if (scope.dependent && !scope.global) {
                /* [temp.dep.type]/9: a class that is a dependent type,
                   known when the declaration is instantiated */
                member_dependent = scope.dependent;
                continue;
            }
            if (scope.global ||
                entity_table[scope.entity].kind != entity::Kind::class_type)
                return not_supported_because(op, "dcl.mptr",
                                             "a pointer to member of the "
                                             "global namespace or a non-class");
            member_class = scope.entity;
            continue;
        }
        if (c.is(punct::STAR)) {
            /* [dcl.ref]/5: "There shall be ... no pointers to references." */
            type::Kind k = type_table[type.unqualified()].kind;
            if (k == type::Kind::lvalue_reference ||
                k == type::Kind::rvalue_reference) {
                if (member_class || member_dependent)
                    /* [dcl.mptr]/3: "A pointer to member shall not point
                       to ... a member with reference type" */
                    return ill_formed(op,
                                      "a pointer to member shall not point "
                                      "to a member with reference type",
                                      "dcl.mptr");
                return ill_formed(
                    op, "there shall be no pointers to references", "dcl.ref");
            }
            if (member_class || member_dependent) {
                /* [dcl.mptr]/3: "or "cv void"" */
                if (fundamental_of(type) == fundamental_type::void_)
                    return ill_formed(op,
                                      "a pointer to member shall not point "
                                      "to cv void",
                                      "dcl.mptr");
                if (member_dependent)
                    type = qualified_type::make(
                        type_table.dependent_pointer_to_member(member_dependent,
                                                               type),
                        cv_none);
                else
                    type = qualified_type::make(
                        type_table.pointer_to_member(member_class, type),
                        cv_none);
                continue;
            }
            VTRY(r, misplaced_function_qualifiers(op, type, false));
            type = qualified_type::make(type_table.pointer_to(type), cv_none);
        } else if (c.is(punct::CARET)) {
            /* [ext:clang_blocks] "a block pointer to function type"; clang
               rejects one to any other type */
            if (type_table[type.unqualified()].kind != type::Kind::function)
                return ill_formed(op,
                                  "a block pointer shall point to a function "
                                  "type",
                                  "ext.clang");
            type = qualified_type::make(type_table.block_pointer_to(type),
                                        cv_none);
        } else if (c.is(punct::AMPERSAND)) {
            VTRY(r, misplaced_function_qualifiers(op, type, false));
            VTRY_SET(r, reference(op, false, type, m));
        } else if (c.is(punct::AMPERSAND_AMPERSAND)) {
            /* [ext.clang] before C++11 an rvalue reference is an
               extension clang accepts with a warning, an error with
               -pedantic-errors: the same reference as in C++11 */
            if (!tokens.files.behavior.has(
                    language_feature::rvalue_references) &&
                tokens.files.behavior.pedantic_errors)
                return ill_formed(op, "an rvalue reference before C++11",
                                  "ext.clang");
            VTRY(r, misplaced_function_qualifiers(op, type, false));
            VTRY_SET(r, reference(op, true, type, m));
        } else if (c.cv_qualifier_seq()) {
            /* [dcl.ptr]/1: the cv-qualifiers apply to the pointer */
            for (auto q : c.elements()) {
                if (!q.is_token())
                    return not_supported_because(
                        op, "dcl.ptr",
                        "a cv-qualifier that is no keyword token");
                VTRY(r, pointer_qualifier(op, q.token(), type));
            }
        } else if (c.is_token()) {
            VTRY(r, pointer_qualifier(op, c.token(), type));
        } else {
            return not_supported_because(
                op, "dcl.ptr", "an unexpected part of a pointer operator");
        }
    }
    return analysis_result::well_formed;
}

/* [temp.dep.constexpr]/2: in a template's own declaration, the non-type
   template-parameter e names (0 if e is no such name) */
entity_index semantic_analysis::value_parameter_named(SyntaxElement e)
{
    if (!e.is_token() || tokens[e.token()].kind != token_kind::identifier)
        return 0;
    lookup_result x =
        lookup_unqualified(tokens.identifier(e.token()), lookup_filter::any);
    entity_index named = x.entity;
    if (!named)
        named = x.unknown_entity;
    if (named && entity_table[named].kind == entity::Kind::none &&
        entity_table[named].template_record &&
        !entity_table[named].held_by_template)
        return named;
    return 0;
}

/* [temp.dep.constexpr]/2: the first non-type template-parameter an
   expression e (a node, not a bare name) names in a template's own
   declaration (0 if none); a name after "::", "." or "->" is a member's */
entity_index semantic_analysis::value_parameter_in(SyntaxElement e)
{
    if (e.is_token())
        return 0;
    SyntaxRef n = e;
    for (token_index t = n.first_token(); t < n.end_token(); t++) {
        if (tokens[t].kind != token_kind::identifier)
            continue;
        if (t > n.first_token() &&
            tokens[t - 1].kind == token_kind::operator_or_punctuator) {
            preprocessing_op_or_punc op =
                preprocessing_op_or_punc_primary(tokens[t - 1].op_or_punc);
            if (op == preprocessing_op_or_punc::COLON_COLON ||
                op == preprocessing_op_or_punc::DOT ||
                op == preprocessing_op_or_punc::ARROW)
                continue;
        }
        if (entity_index named =
                value_parameter_named(SyntaxElement::from_token(t)))
            return named;
    }
    return 0;
}

/* [temp.dep.constexpr]/1-3: the first entity an expression e (a node)
   names that makes it value-dependent (dependent_entity_named: a type
   template-parameter, a function parameter of a dependent type; 0 if
   none); a name after "::", "." or "->" is a member's */
entity_index semantic_analysis::dependent_entity_in(SyntaxElement e)
{
    if (e.is_token())
        return 0;
    SyntaxRef n = e;
    for (token_index t = n.first_token(); t < n.end_token(); t++) {
        if (tokens[t].kind != token_kind::identifier)
            continue;
        if (t > n.first_token() &&
            tokens[t - 1].kind == token_kind::operator_or_punctuator) {
            preprocessing_op_or_punc op =
                preprocessing_op_or_punc_primary(tokens[t - 1].op_or_punc);
            if (op == preprocessing_op_or_punc::COLON_COLON ||
                op == preprocessing_op_or_punc::DOT ||
                op == preprocessing_op_or_punc::ARROW)
                continue;
        }
        if (entity_index named = dependent_entity_named(t, n.first_token()))
            return named;
    }
    return 0;
}

/* [temp.over.link]/5: the node of tag and its operands, made once:
   equal operands, one index (never 0) */
uint32_t semantic_analysis::expression_node_make(uint32_t tag, uint64_t word,
                                                 uint32_t a, uint32_t b)
{
    if (!expression_nodes.size()) {
        expression_nodes.append(structure_node{
            .word = 0, .tag = 0, .a = 0, .b = 0, .dependent_value = 0});
        expression_node_slots.resize(64);
        for (size_t i = 0; i < 64; i++)
            expression_node_slots[i] = 0;
    }
    uint64_t h = (word ^ static_cast<uint64_t>(tag) << 59 ^
                  static_cast<uint64_t>(a) << 29 ^ static_cast<uint64_t>(b)) *
                 0x9e3779b97f4a7c15ull;
    size_t mask = expression_node_slots.size() - 1;
    size_t i = (h >> 32) & mask;
    for (;; i = (i + 1) & mask) {
        uint32_t k = expression_node_slots[i];
        if (!k)
            break;
        const structure_node &n = expression_nodes[k];
        if (n.tag == tag && n.word == word && n.a == a && n.b == b)
            return k;
    }
    auto made = static_cast<uint32_t>(expression_nodes.size());
    expression_nodes.append(structure_node{
        .word = word, .tag = tag, .a = a, .b = b, .dependent_value = 0});
    expression_node_slots[i] = made;
    if (expression_nodes.size() * 2 > expression_node_slots.size()) {
        size_t grown = expression_node_slots.size() * 2;
        expression_node_slots.resize(grown);
        for (size_t j = 0; j < grown; j++)
            expression_node_slots[j] = 0;
        for (uint32_t k = 1; k < expression_nodes.size(); k++) {
            const structure_node &n = expression_nodes[k];
            uint64_t g = (n.word ^ static_cast<uint64_t>(n.tag) << 59 ^
                          static_cast<uint64_t>(n.a) << 29 ^
                          static_cast<uint64_t>(n.b)) *
                         0x9e3779b97f4a7c15ull;
            size_t j = (g >> 32) & (grown - 1);
            while (expression_node_slots[j])
                j = (j + 1) & (grown - 1);
            expression_node_slots[j] = k;
        }
    }
    return made;
}

/* [temp.over.link]/5 for sizeof ( T ) and alignof ( T ), T a type
   template-parameter: the parameter by its position, as a non-type one's
   name is ([abi:expressions] mangles it as st or at <template-param>) */
uint32_t semantic_analysis::size_of_parameter_structure(SyntaxRef n)
{
    if (!n.is(syntax_kind::unary_expression) || n.size() != 4 ||
        !n[0].is_token() ||
        !n[1].is(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return 0;
    structure_tag tag = tag_sizeof_parameter;
    if (n[0].is(standard_keyword::alignof_))
        tag = tag_alignof_parameter;
    else if (!n[0].is(standard_keyword::sizeof_))
        return 0;
    SyntaxElement operand = n[2];
    while (operand.is_node() && SyntaxRef(operand).size() == 1)
        operand = SyntaxRef(operand)[0];
    if (!operand.is_token() ||
        tokens[operand.token()].kind != token_kind::identifier)
        return 0;
    lookup_result x = lookup_unqualified(tokens.identifier(operand.token()),
                                         lookup_filter::any);
    entity_index named = x.entity;
    if (!named)
        named = x.unknown_entity;
    if (!named || !entity_table[named].template_record ||
        entity_table[named].held_by_template)
        return 0;
    const struct type &of = type_table[entity_table[named].type.unqualified()];
    if (of.kind != type::Kind::template_parameter)
        return 0;
    return expression_node_make(tag, entity_table[of.entity].value, 0, 0);
}

/* [temp.over.link]/5: "Two expressions involving template parameters are
   considered equivalent if two function definitions containing the
   expressions would satisfy the one-definition rule": the structure of an
   expression in a template's own declaration ([basic.def.odr]/13.1: "the
   same sequence of tokens", so (N) + 1 is not N + 1, as clang has it), a
   non-type template parameter by its position, another
   name by the entity its lookup finds (a template's own type parameter,
   a member after "::", "." or "->" and a name lookup does not find by
   its identifier), a literal by its value, an operator by its token, a
   node by its kind and children.  Equal structures are one index [impl.clang] */
uint32_t semantic_analysis::expression_structure(SyntaxElement e)
{
    while (e.is_node() && SyntaxRef(e).size() == 1)
        e = SyntaxRef(e)[0];
    if (!e)
        return expression_node_make(tag_none, 0, 0, 0);
    if (e.is_node()) {
        SyntaxRef n = e;
        if (uint32_t sized = size_of_parameter_structure(n))
            return sized;
        uint32_t children = 0;
        for (uint32_t i = n.size(); i-- > 0;)
            children = expression_node_make(
                tag_children, 0, expression_structure(n[i]), children);
        return expression_node_make(tag_node, static_cast<uint64_t>(n.kind()),
                                    children, 0);
    }
    token_index t = e.token();
    const token &k = tokens[t];
    if (k.kind == token_kind::identifier) {
        uint32_t identifier = tokens.identifier(t);
        if (t > 0 && tokens[t - 1].kind == token_kind::operator_or_punctuator) {
            preprocessing_op_or_punc op =
                preprocessing_op_or_punc_primary(tokens[t - 1].op_or_punc);
            if (op == preprocessing_op_or_punc::COLON_COLON ||
                op == preprocessing_op_or_punc::DOT ||
                op == preprocessing_op_or_punc::ARROW)
                return expression_node_make(tag_identifier, 0, identifier, 0);
        }
        if (entity_index named = value_parameter_named(e))
            return expression_node_make(tag_parameter,
                                        entity_table[named].value, 0, 0);
        lookup_result x = lookup_unqualified(identifier, lookup_filter::any);
        if (x.entity && !entity_table[x.entity].instantiation &&
            !entity_table[x.entity].template_record)
            return expression_node_make(tag_entity, 0, x.entity.index(), 0);
        /* (a template's own type parameter, T::v: by its position, as a
           non-type parameter's, [temp.over.link]/6) */
        if (x.entity && entity_table[x.entity].template_record &&
            !entity_table[x.entity].held_by_template) {
            const struct type &of =
                type_table[entity_table[x.entity].type.unqualified()];
            if (of.kind == type::Kind::template_parameter)
                return expression_node_make(
                    tag_type_parameter, entity_table[of.entity].value, 0, 0);
        }
        return expression_node_make(tag_identifier, 0, identifier, 0);
    }
    if (k.literal != literal_kind::none) {
        const literal_value &v = tokens.files.value_of(k);
        uint32_t floating = 0;
        if (k.literal == literal_kind::floating_point_literal)
            floating = expression_node_make(
                tag_floating, v.floating_bits_low,
                static_cast<uint32_t>(v.floating_bits_high),
                static_cast<uint32_t>(v.floating_bits_high >> 32));
        else if (k.literal == literal_kind::string_literal ||
                 k.literal == literal_kind::user_defined_literal)
            floating = expression_node_make(tag_token, t.index(), 0, 0);
        return expression_node_make(
            tag_literal + static_cast<uint32_t>(k.literal), v.value,
            static_cast<uint32_t>(k.type), floating);
    }
    return expression_node_make(
        tag_token,
        static_cast<uint64_t>(k.kind) << 48 |
            static_cast<uint64_t>(static_cast<uint16_t>(k.keyword)) << 24 |
            static_cast<uint64_t>(k.op_or_punc),
        0, 0);
}

/*
 * [dcl.array]/1: "In a declaration T D where D has the form
 *     D1 [ constant-expression_opt ] attribute-specifier-seq_opt
 * ... the type of the declarator-id in D is derived-declarator-type-list
 * array of N T."  /2: without the constant-expression, "array of unknown
 * bound of T".
 */
analysis_result semantic_analysis::array(SyntaxRef at, SyntaxElement bound,
                                         qualified_type &type)
{
    /* [dcl.array]/4: "U is called the array element type; this type shall
       not be a placeholder type, a reference type, a function type, an
       array of unknown bound, or cv void." */
    const struct type element = type_table[type.unqualified()];
    const char *rule = "the array element type shall not be a reference "
                       "type, a function type, an array of unknown bound, or "
                       "cv void";
    if (element.kind == type::Kind::lvalue_reference ||
        element.kind == type::Kind::rvalue_reference ||
        element.kind == type::Kind::function ||
        (element.kind == type::Kind::array && !element.bound_known) ||
        (element.kind == type::Kind::fundamental &&
         element.fundamental == fundamental_type::void_))
        return ill_formed(at, rule, "dcl.array");
    /* an array of an abstract class: ill-formed before C++20 (C++17's
       [dcl.array]/1: "T ... shall not be ... an abstract class type"),
       where clang still reports it */
    if (abstract_class(type))
        return ill_formed(at, "an array of an abstract class",
                          "class.abstract");
    /* [ext:clang_vla] an array of variable length arrays: not analysed */
    if (has_variable_bound(type))
        return not_supported_because(at, "dcl.array",
                                     "an array of variable length arrays");
    if (!bound) {
        type = qualified_type::make(type_table.array_of_unknown_bound_of(type),
                                    cv_none);
        return analysis_result::well_formed;
    }
    /* "The constant-expression shall be a converted constant expression of
       type std::size_t" ([expr.const]/10: "A converted constant expression
       of type T is an expression, implicitly converted to type T, where the
       converted expression is a constant expression and the implicit
       conversion sequence contains only ... integral conversions other than
       narrowing conversions") */
    /* [temp.dep.constexpr]/2: in a template's own declaration, a bound
       that is a non-type template-parameter's name (T (&)[N]) is
       value-dependent: the type records the parameter, which deduction
       ([temp.deduct.type]/8's T[i]) gives a value; each instantiation
       analyses the declarator again with the parameter bound to it */
    if (entity_index named = value_parameter_named(bound)) {
        /* (a parameter of a type template-parameter's type, T i: deduction
           gives T std::size_t, [temp.deduct.type]/20) */
        if (!is_integral(entity_table[named].type) &&
            type_table[entity_table[named].type.unqualified()].kind !=
                type::Kind::template_parameter)
            return not_supported_because(
                at, "temp.dep.constexpr",
                "an array bound parameter that is not integral");
        type = qualified_type::make(
            type_table.array_of_parameter_bound(type, named.index()), cv_none);
        return analysis_result::well_formed;
    }
    /* ... and an expression of one (T (&)[N + 1]) is value-dependent too
       ([temp.dep.constexpr]/2): the type records the parameter and the
       expression's structure (expression_structure; a non-deduced context,
       [temp.deduct.type]/5.3); each instantiation analyses the declarator
       again */
    entity_index depended = value_parameter_in(bound);
    /* ... as is one whose value depends on a type ([temp.dep.constexpr]/2's
       sizeof and alignof of a dependent type-id): char p[sizeof(T)] */
    if (!depended)
        depended = dependent_entity_in(bound);
    if (depended) {
        type = qualified_type::make(
            type_table.array_of_parameter_bound(type, depended.index(),
                                                expression_structure(bound)),
            cv_none);
        return analysis_result::well_formed;
    }
    expression_meaning m;
    /* [ext:clang_vla] whether the bound may be a run-time value; the
       bound's own declarators (a lambda's, a cast's) may not */
    bool run_time_allowed = variable_length_declarator;
    bool constant_required = constant_bound_declarator;
    bool initialized_array = initialized_declarator;
    scoped_value<bool> inner(variable_length_declarator, false);
    scoped_value<bool> inner_initialized(initialized_declarator, false);
    scoped_value<bool> inner_constant(constant_bound_declarator, false);
    VTRY(r, expression(bound, m));
    VTRY_SET(r, operand_value(at, m));
    /* [expr.const]/10: an integral promotion of an unscoped
       enumeration */
    promote_enumeration(m);
    /* [expr.const]/8: a class object is contextually implicitly converted
       to an integral or unscoped enumeration type */
    if (type_table[m.type.unqualified()].kind == type::Kind::class_type) {
        VTRY_SET(r, switch_class_condition(at, m, false));
        promote_enumeration(m);
    }
    const struct type of_bound = type_table[m.type.unqualified()];
    if (of_bound.kind == type::Kind::enumeration ||
        of_bound.kind == type::Kind::class_type ||
        of_bound.kind == type::Kind::none)
        return not_supported_because(
            at, "expr.const", "an array bound of enumeration or class type");
    if (!is_integral(m.type))
        return ill_formed(at,
                          "the constant-expression shall be a converted "
                          "constant expression of type std::size_t",
                          "dcl.array");
    /* a bound that is not a constant expression: a variable length array
       (C99's, clang's extension), or one clang folds */
    bool constant = false;
    VTRY_SET(r, integral_constant_expression(at, m, constant));
    constness fold = constness::unknown;
    /* [ext:clang_vla] one that reads nothing clang folds where no array may
       be variable, "variable length array folded to constant array as an
       extension"; an automatic variable's stays variable unless an
       initializer needs it constant */
    if (!constant && m.node && !depends_on_run_time_state(m.node)) {
        constant_value folded;
        fold = fold_constant(m.node, folded);
        if (fold == constness::constant &&
            (!run_time_allowed || initialized_array)) {
            evaluated_meaning(m, folded);
            constant = true;
            VTRY_SET(r, extension_used(diagnostic_id::sema_folded_array_bound,
                                       at.first_token()));
        }
    }
    if (!constant) {
        /* [ext:clang_vla] clang's and GCC's variable length array in C++:
           "variable length arrays in C++ are a Clang extension"
           (-Wvla-cxx-extension, off unless asked): a block-scope
           variable's array, of one dimension with run-time bounds (the
           element type has none), whose bound is evaluated where it is
           declared and converted to std::size_t */
        /* [dcl.array]/1: where no array may be variable, a bound that reads
           a variable not usable in constant expressions or a block-scope
           variable's value ([impl.clang] not folded either; in an
           instantiation reported at the template) */
        uint32_t read = m.node;
        while (read && semantics[read].kind == semantic_node::Kind::conversion)
            read = semantics[read].a;
        bool automatic_read =
            read && semantics[read].kind == semantic_node::Kind::entity &&
            semantics[read].a &&
            entity_table[semantics[read].entity_a()].kind ==
                entity::Kind::variable &&
            entity_table[semantics[read].entity_a()].automatic &&
            !entity_table[semantics[read].entity_a()].constexpr_;
        if (constant_required && !instantiation_depth &&
            ((evaluation_trace.not_constant_certain &&
              not_constant_by_variable_read()) ||
             automatic_read || fold == constness::not_constant))
            return ill_formed(at,
                              "the constant-expression shall be a converted "
                              "constant expression of type std::size_t",
                              "dcl.array");
        if (!run_time_allowed || !m.node ||
            (!depends_on_run_time_state(m.node) && fold != constness::constant))
            return not_supported_because(
                at, "expr.const",
                "a non-constant array bound where none may be variable");
        if (has_variable_bound(type))
            return not_supported_because(
                at, "dcl.array", "a multidimensional variable length array");
        VTRY_SET(r, extension_used(diagnostic_id::sema_variable_length_array,
                                   at.first_token()));
        type = qualified_type::make(
            type_table.array_of_variable_bound(type, m.node), cv_none);
        return analysis_result::well_formed;
    }
    const implementation_defined_behavior &b = tokens.files.behavior;
    fundamental_type f = fundamental_of(m.type);
    __int128 value = integer_value(b, f, m.value);
    /* a negative value narrows: clang's "array size is negative" */
    if (value < 0)
        return ill_formed(at,
                          "the constant-expression shall be a converted "
                          "constant expression of type std::size_t, whose "
                          "conversion is not narrowing",
                          "dcl.array");
    /* an array too large for the address space: clang's error, by size */
    /* [dcl.array]/1, [implimits]: the whole array, element size times
       bound, is an object the implementation must be able to size: clang
       rejects 2^61 bytes and more, where the product would wrap */
    /* (the element's size is asked for a bound of 2^24 or more only: a
       small array of a class template's specialization is not to
       instantiate it here, [temp.inst]/6) */
    bool too_large = value >= (static_cast<__int128>(1) << 61);
    if (!too_large && value >= (1 << 24))
        too_large = value * static_cast<__int128>(size_of_type(type)) >=
                    (static_cast<__int128>(1) << 61);
    if (too_large)
        return ill_formed(bound, "an array of this many bytes is too large",
                          "dcl.array");
    /* "N shall be greater than zero": zero is clang's extension */
    if (!value) {
        VTRY_SET(r, extension_used(diagnostic_id::sema_zero_length_array,
                                   at.first_token()));
    }
    type = qualified_type::make(
        type_table.array_of(type, static_cast<uint64_t>(value)), cv_none);
    return analysis_result::well_formed;
}

/*
 * [ext:clang_vla] whether the value of the expression node n can differ
 * from one execution to the next: it reads an object, calls a function or
 * modifies something.  One that does not and is no constant expression is
 * one clang folds as an extension ((unsigned long)(int *)0 + 1), not a
 * variable length array's bound.
 */
bool semantic_analysis::depends_on_run_time_state(uint32_t n) const
{
    const semantic_node &x = semantics[n];
    switch (x.kind) {
    case semantic_node::Kind::constant:
    case semantic_node::Kind::entity:
        return false;
    case semantic_node::Kind::conversion:
        if (x.op == static_cast<uint8_t>(conversion_kind::lvalue_to_rvalue)) {
            /* [impl.clang] a fold reads a static const integral variable's
               initializer (one not a constant expression where it appeared) */
            const semantic_node &read = semantics[x.a];
            if (read.kind != semantic_node::Kind::entity || !read.a)
                return true;
            const entity &v = entity_table[read.entity_a()];
            return v.kind != entity::Kind::variable || v.automatic ||
                   !v.definition || !v.type.cv().has(cv_const) ||
                   v.type.cv().has(cv_volatile) || !is_integral(v.type);
        }
        return depends_on_run_time_state(x.a);
    case semantic_node::Kind::unary:
    case semantic_node::Kind::address:
    case semantic_node::Kind::member:
        return depends_on_run_time_state(x.a);
    case semantic_node::Kind::binary:
    case semantic_node::Kind::logical_and:
    case semantic_node::Kind::logical_or:
    case semantic_node::Kind::comma:
    case semantic_node::Kind::subscript:
        return depends_on_run_time_state(x.a) || depends_on_run_time_state(x.b);
    case semantic_node::Kind::conditional:
        return depends_on_run_time_state(x.a) ||
               depends_on_run_time_state(x.b) || depends_on_run_time_state(x.c);
    default:
        return true;
    }
}

/*
 * [ext:clang_vla] a declaration whose type has a variable length array in
 * it: clang accepts one as an automatic variable, of one dimension, not
 * initialized ("variable-sized object may not be initialized", also for
 * = {} in C++), whose elements need no construction or destruction here;
 * a pointer to one, or a block-scope typedef of one, whose bound is
 * evaluated where the type is first used.  permitted: the declaration is
 * a block-scope variable's or typedef's (the declarator was analysed with
 * run-time bounds allowed).
 */
analysis_result semantic_analysis::variable_length_declaration(
    SyntaxRef declaration, qualified_type type, bool permitted,
    bool initialized, bool typedef_)
{
    type::Kind outer = type_table[type.unqualified()].kind;
    /* [impl.clang] "variably-modified type cannot be used in a constexpr
       function", for a typedef */
    if (typedef_ && function_state.active && function_state.function &&
        entity_table[function_state.function].constexpr_)
        return ill_formed(declaration,
                          "a variably modified type is not used in a "
                          "constexpr function",
                          "ext.clang");
    if (permitted && (typedef_ || outer == type::Kind::pointer))
        return analysis_result::well_formed;
    if (!permitted || !variable_length_array(type))
        return not_supported_because(
            declaration, "dcl.array",
            "a variable length array in this kind of declaration");
    if (initialized)
        return ill_formed(declaration,
                          "a variable length array shall not be initialized",
                          "ext.clang");
    qualified_type element = type_table[type.unqualified()].operand;
    if (!size_of_type(element) || has_variable_bound(element))
        return not_supported_because(
            declaration, "dcl.array",
            "a variable length array of this element type");
    entity_index record = element_class(element);
    if (record) {
        /* the elements would be constructed and destroyed in a loop at
           run time */
        if (!is_class_entity(record) || destroys(record) ||
            (has_constructors(record) &&
             !trivial_defaulted_default_constructor(record)))
            return not_supported_because(
                declaration, "dcl.init",
                "a variable length array of a non-trivial class");
    }
    /* [dcl.constexpr]: not a literal type's variable */
    if (function_state.function &&
        entity_table[function_state.function].constexpr_)
        return not_supported_because(
            declaration, "dcl.constexpr",
            "a variable length array in a constexpr function");
    return analysis_result::well_formed;
}

/*
 * [dcl.meaning]/1: "A declarator contains exactly one declarator-id; it
 * names the entity that is declared."  The declarator-id of d when it is an
 * identifier, without analysing the rest of d: a template-id's template
 * name, an operator's first token (operator), 0 for a qualified-id, a
 * destructor's ~ class-name or none (DeclaratorParts).
 */
token_index semantic_analysis::declarator_id(SyntaxElement d) const
{
    SyntaxElement id = DeclaratorParts(d).id;
    if (id.is_identifier())
        return id.token();
    if (id.is(syntax_kind::simple_template_id)) {
        if (id[0].is_identifier())
            return id[0].token();
        return 0;
    }
    if (id.is(syntax_kind::operator_function_id,
              syntax_kind::literal_operator_id,
              syntax_kind::conversion_function_id))
        return id.first_token();
    return 0;
}

/* whether a template-declaration's innermost declaration is a
   function-definition or a simple-declaration with declarators (a list,
   or the one declarator of a function template's declaration) */
static bool declares_by_declarator(SyntaxRef d)
{
    while ((d.template_declaration() || d.explicit_specialization()) &&
           d.back().is_node())
        d = d.back();
    if (d.function_definition() || d.is(syntax_kind::deduction_guide))
        return true;
    /* (a friend function template's: a member-declaration, [temp.friend]) */
    if (!d.simple_declaration() && !d.is(syntax_kind::member_declaration))
        return false;
    for (auto c : d.elements())
        if (c.is(syntax_kind::init_declarator_list,
                 syntax_kind::init_declarator, syntax_kind::declarator,
                 syntax_kind::noptr_declarator, syntax_kind::ptr_declarator))
            return true;
    return false;
}

/* the alias-declaration a declaration is, or a template-declaration's (an
   alias template), else the declaration itself */
static SyntaxRef alias_declaration_of(SyntaxRef d)
{
    while (d.template_declaration() && d.size() && d.back().is_node())
        d = d.back();
    return d;
}

/*
 * [expr.prim.id.qual]: whether the identifier at t, between first and end,
 * is part of a qualified name: after :: or ::~, or before :: (after its
 * template-argument-list, if any).  Such a name is looked up, in the
 * current scope or in the qualifier's; no declaration here declares it.
 */
bool semantic_analysis::qualified_or_qualifier(token_index t, token_index first,
                                               token_index end) const
{
    auto punctuator = [&](token_index at, preprocessing_op_or_punc op) {
        const token &x = tokens[at];
        return x.kind == token_kind::operator_or_punctuator &&
               preprocessing_op_or_punc_primary(x.op_or_punc) == op;
    };
    if (t > first) {
        token_index before{t.index() - 1};
        if (punctuator(before, preprocessing_op_or_punc::COLON_COLON) ||
            punctuator(before, preprocessing_op_or_punc::TILDE))
            return true;
    }
    token_index next = t;
    next++;
    if (next < end && punctuator(next, preprocessing_op_or_punc::LESS)) {
        int angles = 0;
        for (; next < end; next++) {
            if (punctuator(next, preprocessing_op_or_punc::LESS))
                angles++;
            else if (punctuator(next, preprocessing_op_or_punc::GREATER))
                angles--;
            else if (punctuator(next,
                                preprocessing_op_or_punc::GREATER_GREATER))
                angles -= 2;
            if (angles <= 0)
                break;
        }
        if (next < end)
            next++;
    }
    return next < end &&
           punctuator(next, preprocessing_op_or_punc::COLON_COLON);
}

/*
 * [dcl.enum]/1: "Its name becomes an enum-name within its scope", also of
 * an enum-specifier analysis gave up in before it declared the
 * enumeration (at its enum-base): the name is held, so that a lookup of it
 * does not find an enumeration of an enclosing scope, and one an
 * opaque-enum-declaration declared before has enumerators not known (no
 * underlying type, as enum_specifier leaves a definition it gave up in).
 */
void semantic_analysis::hold_enum_name(SyntaxRef declaration)
{
    if (!declaration.is(syntax_kind::simple_declaration))
        return;
    for (SyntaxElement part : declaration.elements()) {
        if (!part.is(syntax_kind::decl_specifier_seq))
            continue;
        for (SyntaxElement spec : part.elements()) {
            if (!spec.is(syntax_kind::enum_specifier) || !spec.size() ||
                !spec[0].is(syntax_kind::enum_head))
                continue;
            for (SyntaxElement c : spec[0].elements()) {
                if (!c.is_identifier())
                    continue;
                uint32_t name = tokens.identifier(c.token());
                entity_index found = entity_table.find(current_scope, name);
                if (!found) {
                    entity_index e = entity_table.make(entity::Kind::none, name,
                                                       current_scope);
                    entity_table.bind(current_scope, name, e);
                    note_held(e);
                } else if (auto enumeration = as_enumeration(found)) {
                    if (!enumeration->defined())
                        enumeration->abandon();
                }
            }
        }
    }
}

/*
 * A declaration not analysed (unsupported or not parsed) still declares
 * its names, and a later declaration of one of them is a redeclaration whose
 * meaning depends on this one ([basic.link]/11, [dcl.stc]/6 ...): the names
 * found are bound to an entity of no kind, which makes such a declaration
 * unsupported too.
 */
void semantic_analysis::hold_names(SyntaxRef declaration)
{
    owned_array<token_index> ids;
    /* [over.oper]/1: an operator function, or a conversion function, it
       may declare: the meaning of operators on classes and enumerations is
       not known from now on */
    for (token_index t = declaration.first_token(); t < declaration.end_token();
         t++)
        if (tokens[t].kind == token_kind::keyword &&
            syntax_parser.keyword_of(tokens[t]) ==
                standard_keyword::operator_) {
            operators_held = true;
            if (!operators_held_at) {
                operators_held_at = t;
                operators_holder = declaration;
            }
        }
    if (declaration.is(syntax_kind::linkage_specification)) {
        /* extern "C" { ... }: the declarations in it are the scope's */
        for (auto c : declaration.elements()) {
            if (c.is_token())
                continue;
            if (c.declarations()) {
                for (auto d : c.elements())
                    if (d.is_node())
                        hold_names(d);
                continue;
            }
            hold_names(c);
        }
        return;
    }
    /* [temp.expl.spec]/1: an explicit specialization of a member of a
       specialization (B<0>::v) that was not analysed leaves that member
       not known: the class template is held, so that no later use takes
       the primary template's member for it */
    auto hold_specialized_class = [&](SyntaxElement d) {
        if (!declaration.is(syntax_kind::explicit_specialization))
            return;
        SyntaxElement id = DeclaratorParts(d).id;
        if (!id || id.is_token())
            return;
        token_index first = id.first_token();
        token_index next = first;
        next++;
        if (tokens[first].kind == token_kind::identifier &&
            next < id.end_token() &&
            is_operator(tokens[next], preprocessing_op_or_punc::LESS))
            ids.append(first);
    };
    /* the declarator-ids of a simple-declaration or function-definition */
    auto declarator_ids = [&](SyntaxRef d) {
        for (auto c : d.elements()) {
            if (c.init_declarators()) {
                for (auto i : c.elements()) {
                    name_operator_declarator(i);
                    token_index id = declarator_id(i);
                    ids.append(id);
                    if (!id)
                        hold_specialized_class(i);
                }
            } else if (c.identifier_list()) {
                /* [dcl.struct.bind]/1: a structured binding declaration's
                   identifiers */
                for (auto i : c.elements())
                    if (i.is_identifier())
                        ids.append(i.token());
            } else {
                name_operator_declarator(c);
                token_index id = declarator_id(c);
                ids.append(id);
                if (!id)
                    hold_specialized_class(c);
            }
        }
    };
    bool by_declarator = parsed_completely(declaration) &&
                         (declaration.is(syntax_kind::simple_declaration,
                                         syntax_kind::function_definition,
                                         syntax_kind::condition));
    /* [dcl.fct.def.general]/1: a function-definition whose body is not
       parsed still has its decl-specifier-seq and declarator: it declares
       the declarator-id and only uses the names of the rest (a return
       type) */
    auto function_head_parsed = [&](SyntaxRef f) {
        for (auto c : f.elements())
            if (c.is_node() &&
                !c.is(syntax_kind::function_body,
                      syntax_kind::function_try_block) &&
                !parsed_completely(c))
                return false;
        return true;
    };
    if (!by_declarator && declaration.is(syntax_kind::function_definition))
        by_declarator = function_head_parsed(declaration);
    /* the same for a function template's definition: its template-head
       and declarator parsed, its body not (a _BitInt type in it): the
       declarator-id is what it declares, not the names its return type
       uses (size_t) */
    bool template_head_declares = false;
    bool headed = declaration.is(syntax_kind::template_declaration,
                                 syntax_kind::explicit_specialization);
    if (!by_declarator && headed) {
        SyntaxRef last = declaration;
        bool heads_parsed = true;
        while (
            (last.template_declaration() || last.explicit_specialization()) &&
            last.size() && last.back().is_node()) {
            for (auto c : last.elements())
                if (c.is_node() && c.index() != last.back().index() &&
                    !parsed_completely(c))
                    heads_parsed = false;
            last = last.back();
        }
        if (heads_parsed && last.function_definition() &&
            function_head_parsed(last)) {
            by_declarator = true;
            template_head_declares = true;
        }
    }
    /* a template or explicit specialization of a function or of
       declarators declares what its declarator-ids name (below), not the
       types its declaration or its template-arguments name
       ([temp.expl.spec]/1): of C<A>::f nothing in this scope, of f<A> the
       template's name */
    if (!by_declarator && headed && parsed_completely(declaration))
        by_declarator = declares_by_declarator(declaration);
    /* A parsed class template specialization declares its class-head name;
       its template arguments and base clause name existing entities. */
    bool class_template = false;
    SyntaxRef inner = declaration;
    bool specializes = false;
    while ((inner.template_declaration() || inner.explicit_specialization()) &&
           inner.size() && inner.back().is_node()) {
        if (inner.explicit_specialization())
            specializes = true;
        inner = inner.back();
    }
    if (inner != declaration && parsed_completely(inner)) {
        for (SyntaxElement part : inner.elements()) {
            if (!part.is(syntax_kind::decl_specifier_seq))
                continue;
            for (SyntaxElement spec : part.elements()) {
                if (spec.is(syntax_kind::elaborated_type_specifier) &&
                    spec.size()) {
                    SyntaxElement name = spec[spec.size() - 1];
                    if (name.is_identifier()) {
                        ids.append(name.token());
                        class_template = true;
                    } else if (SyntaxElement t =
                                   name.simple_template_id().template_name()) {
                        ids.append(t.token());
                        class_template = true;
                    }
                    continue;
                }
                if (!spec.is(syntax_kind::class_specifier) || !spec.size())
                    continue;
                SyntaxElement name = class_head_name(spec[0]);
                /* [class.mem]: a member class (template) defined outside its
                   class (S<T>::X) declares a name of that class's scope, not
                   this one: it holds none; an explicit or partial
                   specialization of one (not analysed) holds the class's
                   name, for what the member is then is not known */
                if (!specializes && name.is_node() &&
                    name.qualified_class_head_name() && name.size() == 2 &&
                    name[1].is_identifier()) {
                    class_template = true;
                    continue;
                }
                if (name.is_identifier()) {
                    ids.append(name.token());
                    class_template = true;
                } else if (SyntaxElement t =
                               name.simple_template_id().template_name()) {
                    ids.append(t.token());
                    class_template = true;
                }
            }
        }
    }
    if (declaration.is(syntax_kind::using_directive)) {
        /* [namespace.udir]: what it makes visible is not known */
        note_unknown_scope(current_scope);
        return;
    }
    if (declaration.is(syntax_kind::using_declaration,
                       syntax_kind::namespace_alias_definition)) {
        /* the names they bring into the scope: each using-declarator's
           last identifier, the alias; not the namespaces and classes
           named on the way */
        owned_array<SyntaxRef> work;
        work.append(declaration);
        while (!work.empty()) {
            SyntaxRef x = work.back();
            work.resize(work.size() - 1);
            if (x.is(syntax_kind::nested_name_specifier,
                     syntax_kind::qualified_namespace_specifier))
                continue;
            for (uint32_t i = 0; i < x.size(); i++) {
                SyntaxElement c = x[i];
                if (!c.is_token())
                    work.append(c);
                else if (c.is_identifier() &&
                         (x.is(syntax_kind::using_declarator) ||
                          (x == declaration && i == 1)))
                    ids.append(c.token());
            }
        }
    } else if (alias_declaration_of(declaration)
                   .is(syntax_kind::alias_declaration)) {
        /* [dcl.typedef]/2: an alias-declaration declares the identifier
           after using; the names in its type-id are used, not declared
           (holding them would hide a using-declaration's name from every
           later lookup) */
        SyntaxRef alias = alias_declaration_of(declaration);
        if (alias.size() > 1 && alias[1].is_identifier())
            ids.append(alias[1].token());
    } else if (declaration.is(syntax_kind::explicit_instantiation)) {
        /* [temp.explicit]/1, /3: an explicit instantiation names a
           specialization of a template declared before: the names outside
           parentheses, brackets, braces and template-argument-lists (the
           template's, the member's); the classes its template-arguments
           name are used, and holding them would leave them, and the
           symbols of their members, unknown.  So are the types of a
           function's or variable's decl-specifier-seq, and a name before
           :: ([expr.prim.id.qual]) is looked up, not declared: holding
           the std of template std::string f<int>(int); would hide the
           namespace from every later lookup */
        token_index start = declaration.first_token();
        SyntaxElement instantiated = declaration[declaration.size() - 1];
        if (instantiated.is(syntax_kind::simple_declaration)) {
            token_index specifiers_end = 0;
            bool declarators = false;
            for (auto c : instantiated.elements()) {
                if (c.is(syntax_kind::decl_specifier_seq))
                    specifiers_end = c.end_token();
                else if (c.is_node() && c.init_declarators())
                    declarators = true;
            }
            if (declarators && specifiers_end)
                start = specifiers_end;
        }
        int depth = 0;
        int angles = 0;
        for (token_index t = start; t < declaration.end_token(); t++) {
            const token &tok = tokens[t];
            if (tok.kind == token_kind::operator_or_punctuator) {
                switch (preprocessing_op_or_punc_primary(tok.op_or_punc)) {
                case preprocessing_op_or_punc::LEFT_PARENTHESIS:
                case preprocessing_op_or_punc::LEFT_BRACKET:
                case preprocessing_op_or_punc::LEFT_BRACE:
                    depth++;
                    break;
                case preprocessing_op_or_punc::RIGHT_PARENTHESIS:
                case preprocessing_op_or_punc::RIGHT_BRACKET:
                case preprocessing_op_or_punc::RIGHT_BRACE:
                    depth--;
                    break;
                case preprocessing_op_or_punc::LESS:
                    if (!depth)
                        angles++;
                    break;
                case preprocessing_op_or_punc::GREATER:
                    if (!depth && angles)
                        angles--;
                    break;
                case preprocessing_op_or_punc::GREATER_GREATER:
                    if (!depth && angles)
                        angles--;
                    if (!depth && angles)
                        angles--;
                    break;
                default:
                    break;
                }
                continue;
            }
            if (tok.kind != token_kind::identifier || depth || angles)
                continue;
            if (qualified_or_qualifier(t, start, declaration.end_token()))
                continue;
            ids.append(t);
        }
    } else if (!by_declarator && !class_template) {
        /* the declarators are not known (a declaration not parsed, or of
           a kind analysis has no rules for: a template, a
           using-declaration, ...): every identifier outside parentheses,
           brackets and braces, which holds more names than the declaration
           declares and so only makes more declarations unsupported */
        int depth = 0;
        /* [dcl.init]/1: an initializer declares no name; the
           names after = (up to the next declarator's comma, not one of a
           template-argument-list) are used */
        bool initializer = false;
        int initializer_angles = 0;
        auto is_punctuator_at = [&](token_index at,
                                    preprocessing_op_or_punc op) {
            const token &x = tokens[at];
            return x.kind == token_kind::operator_or_punctuator &&
                   preprocessing_op_or_punc_primary(x.op_or_punc) == op;
        };
        auto is_scope_operator = [&](token_index at) {
            const token &x = tokens[at];
            return x.kind == token_kind::operator_or_punctuator &&
                   preprocessing_op_or_punc_primary(x.op_or_punc) ==
                       preprocessing_op_or_punc::COLON_COLON;
        };
        /* not a template-head's: its names are the template's parameters
           and what their types and defaults name ([temp.param]) */
        token_index start = declaration.first_token();
        for (SyntaxRef x = declaration;
             x.is(syntax_kind::template_declaration) && x.size() >= 2 &&
             x[0].is(syntax_kind::template_head) && !x[x.size() - 1].is_token();
             x = x[x.size() - 1])
            start = x[0].end_token();
        for (token_index t = start; t < declaration.end_token(); t++) {
            const token &tok = tokens[t];
            /* a name before or after :: is a qualifier or a member of
               another scope declared again ([dcl.meaning]/1), not a name
               this declaration brings into the scope */
            bool qualified =
                (t + 1 < declaration.end_token() && is_scope_operator(t + 1)) ||
                (t > declaration.first_token() && is_scope_operator(t - 1));
            /* a typename-specifier's simple-template-id before ::
               (typename only_int<T>::type) names a type, never what the
               declaration declares; its template-arguments neither */
            if (tok.kind == token_kind::identifier && !depth && !qualified &&
                t > declaration.first_token() &&
                syntax_parser.keyword_of(tokens[t - 1]) ==
                    standard_keyword::typename_ &&
                t + 1 < declaration.end_token() &&
                is_punctuator_at(t + 1, preprocessing_op_or_punc::LESS)) {
                token_index close = 0;
                int angles = 0, nested = 0;
                for (token_index k = t + 1;
                     k < declaration.end_token() && !close; k++) {
                    if (is_punctuator_at(
                            k, preprocessing_op_or_punc::LEFT_PARENTHESIS) ||
                        is_punctuator_at(
                            k, preprocessing_op_or_punc::LEFT_BRACKET) ||
                        is_punctuator_at(k,
                                         preprocessing_op_or_punc::LEFT_BRACE))
                        nested++;
                    else if (is_punctuator_at(
                                 k,
                                 preprocessing_op_or_punc::RIGHT_PARENTHESIS) ||
                             is_punctuator_at(
                                 k, preprocessing_op_or_punc::RIGHT_BRACKET) ||
                             is_punctuator_at(
                                 k, preprocessing_op_or_punc::RIGHT_BRACE))
                        nested--;
                    else if (!nested && is_punctuator_at(
                                            k, preprocessing_op_or_punc::LESS))
                        angles++;
                    else if (!nested &&
                             is_punctuator_at(
                                 k, preprocessing_op_or_punc::GREATER) &&
                             --angles == 0)
                        close = k;
                    if (nested < 0)
                        break;
                }
                if (close && close + 1 < declaration.end_token() &&
                    is_scope_operator(close + 1)) {
                    t = close;
                    continue;
                }
            }
            if (tok.kind == token_kind::identifier && !depth && !qualified &&
                !initializer)
                ids.append(t);
            if (tok.kind != token_kind::operator_or_punctuator)
                continue;
            switch (preprocessing_op_or_punc_primary(tok.op_or_punc)) {
            case preprocessing_op_or_punc::EQUAL:
                if (!depth)
                    initializer = true;
                break;
            case preprocessing_op_or_punc::LESS:
                if (initializer && !depth &&
                    tokens[t - 1].kind == token_kind::identifier)
                    initializer_angles++;
                break;
            case preprocessing_op_or_punc::GREATER:
                if (initializer && !depth && initializer_angles)
                    initializer_angles--;
                break;
            case preprocessing_op_or_punc::GREATER_GREATER:
                if (initializer && !depth) {
                    if (initializer_angles > 2)
                        initializer_angles -= 2;
                    else
                        initializer_angles = 0;
                }
                break;
            case preprocessing_op_or_punc::COMMA:
                if (!depth && !initializer_angles)
                    initializer = false;
                break;
            case preprocessing_op_or_punc::LEFT_BRACE:
            case preprocessing_op_or_punc::LEFT_BRACKET:
            case preprocessing_op_or_punc::LEFT_PARENTHESIS:
                depth++;
                break;
            case preprocessing_op_or_punc::RIGHT_BRACE:
            case preprocessing_op_or_punc::RIGHT_BRACKET:
            case preprocessing_op_or_punc::RIGHT_PARENTHESIS:
                depth--;
                break;
            default:
                break;
            }
        }
    } else if (declaration.is(syntax_kind::condition)) {
        if (declaration.size() > 1)
            ids.append(declarator_id(declaration[1]));
    } else if (!headed) {
        /* (a template's: its declaration's, below) */
        declarator_ids(declaration);
    }
    /* a template's declaration: its declarator-ids too, which may be in
       parentheses (template<class T> void (f)(T);) */
    bool by_template = declaration.is(syntax_kind::template_declaration,
                                      syntax_kind::explicit_specialization);
    for (SyntaxRef inner2 = declaration;
         inner2.is(syntax_kind::template_declaration,
                   syntax_kind::explicit_specialization);) {
        auto t = inner2;
        if (!t.size() || inner2[t.size() - 1].is_token())
            break;
        inner2 = inner2[t.size() - 1];
        if ((inner2.is(syntax_kind::simple_declaration,
                       syntax_kind::member_declaration,
                       syntax_kind::function_definition)) &&
            (parsed_completely(inner2) ||
             (template_head_declares &&
              inner2.is(syntax_kind::function_definition))))
            declarator_ids(inner2);
    }
    hold_enum_name(declaration);
    for (token_index id : ids) {
        if (!id)
            continue;
        uint32_t name = tokens.identifier(id);
        entity_index found = entity_table.find(current_scope, name);
        bool defines_namespace =
            declaration.is(syntax_kind::named_namespace_definition,
                           syntax_kind::unnamed_namespace_definition,
                           syntax_kind::nested_namespace_definition);
        if (found && defines_namespace &&
            entity_table[found].kind == entity::Kind::namespace_entity &&
            entity_table[found].name == name &&
            entity_table[found].enclosing == current_scope) {
            /* a namespace-definition that was not analysed: the
               namespace's members are not all known; the namespace is
               still the namespace */
            note_unknown_scope(found);
            continue;
        }
        if (found &&
            (entity_table.bound_by_using(current_scope, name) ||
             entity_table[found].kind == entity::Kind::namespace_entity)) {
            /* the name of another scope's entity, brought here by a
               using-declaration: here it is not known from now on */
            entity_index e =
                entity_table.make(entity::Kind::none, name, current_scope);
            entity_table.bind(current_scope, name, e);
            continue;
        }
        if (found &&
            (entity_table[found].kind == entity::Kind::class_type ||
             entity_table[found].kind == entity::Kind::enumeration) &&
            declared_by(found, declaration)) {
            /* a declarator-id never names the class or enumeration its
               declaration's specifier defines (typedef struct S {...} S
               __attribute__((aligned(8)))): the name is the declarator's
               entity's, not known; the class stays the one an
               elaborated-type-specifier would find, behind it
               ([basic.scope.hiding]/2) */
            entity_index e =
                entity_table.make(entity::Kind::none, name, current_scope);
            entity_table[e].held_by_template = by_template;
            note_held(e);
            entity_table.set(entity_table[e], &entity_details::hidden_type,
                             found);
            entity_table.bind(current_scope, name, e);
            continue;
        }
        if (found) {
            /* a declaration of the name that analysis could not follow
               (an overload, a redeclaration with default arguments ...):
               what the name denotes is not known from here on */
            if (!declared_by(found, declaration) &&
                !(hold_ill_formed &&
                  entity_table[found].kind == entity::Kind::function)) {
                entity_table[found].kind = entity::Kind::none;
                if (by_template)
                    entity_table[found].held_by_template = true;
                note_held(found);
                /* a function template's name declared again (an explicit
                   specialization, an overload): its calls need more than
                   the template */
                for (function_template &t : function_templates)
                    if (t.name == found)
                        t.unusable = true;
            }
            continue;
        }
        entity_index e =
            entity_table.make(entity::Kind::none, name, current_scope);
        entity_table[e].held_by_template = by_template;
        note_held(e);
        entity_table.bind(current_scope, name, e);
    }
}

/* whether the node is one of the entity's declarations */
bool semantic_analysis::declared_by(entity_index e, SyntaxRef node) const
{
    for (uint32_t d = entity_table[e].first_declaration; d;
         d = entity_table.declaration(d).next)
        if (entity_table.declaration(d).node == node)
            return true;
    return false;
}

/*
 * [dcl.meaning]/1: "When the declarator-id is qualified, the declaration shall
 * refer to a previously declared member of the class or namespace to which the
 * qualifier refers (or, in the case of a namespace, of an element of the inline
 * namespace set of that namespace) or to a specialization thereof; the member
 * shall not merely have been introduced by a using-declaration in the scope of
 * the class or namespace nominated by the nested-name-specifier of the
 * declarator-id."  Such a declaration is one of namespace scope
 * ([class.mfct]/2, [namespace.memdef]/2).
 */
analysis_result semantic_analysis::declarator_qualifier(SyntaxRef nested,
                                                        declarator_meaning &m)
{
    VTRY_VALUE(scope, nested_name_specifier(nested));
    /* ([temp.fct]/1: a function template's parameters make a scope of
       their own at namespace scope, which a namespace-qualified
       declarator-id there is in: template<class T> void N::f(T) {})
       */
    bool template_head_at_namespace =
        is_namespace(scope.entity) &&
        (substituting_function_declarator || instantiating ||
         (!function_state.active && !defining_class &&
          entity_table[current_scope].template_scope &&
          is_namespace(entity_table[current_scope].enclosing)));
    if (!template_head_at_namespace &&
        (at_block_scope() || function_state.active ||
         (defining_class && !friend_declarator))) {
        /* (clang warns of a class's own name as extra qualification, and
           a template's parameters make a scope that is_block_scope takes
           for a block's: neither is judged) */
        if (function_state.active ||
            (defining_class && scope.entity != defining_class &&
             !tokens.files.behavior.microsoft_extensions))
            return ill_formed(nested,
                              "a qualified declarator at block or class scope",
                              "dcl.meaning");
        return not_supported_because(
            nested, "dcl.meaning",
            "a qualified declarator at block or class scope");
    }
    /* [basic.lookup.qual]/3: what follows the qualified-id is looked up in
       its namespace, not in the class a friend declaration is in */
    defining_class = 0;
    if (is_namespace(scope.entity)) {
        m.qualified_namespace = true;
        m.namespace_qualifier = scope.entity;
        return analysis_result::well_formed;
    }
    require_complete(scope.entity);
    const entity &c = entity_table[scope.entity];
    if (c.kind != entity::Kind::class_type || !c.details().size)
        return not_supported_because(
            nested, "basic.lookup.qual",
            "a declarator qualified by an incomplete or non-class type");
    m.qualifier = scope.entity;
    return analysis_result::well_formed;
}

namespace
{

/* an alignment-specifier, or an attribute-specifier-seq of them alone */
bool alignments_only(SyntaxElement n)
{
    if (n.is(syntax_kind::alignment_specifier))
        return true;
    if (!n.is(syntax_kind::attribute_specifier_seq))
        return false;
    for (auto child : n.elements())
        if (!child.is(syntax_kind::alignment_specifier))
            return false;
    return true;
}

} // namespace

/*
 * The type the declarator d gives its declarator-id, from the type T of
 * the decl-specifier-seq (type on entry).
 *
 * In noptr-declarator's left-recursive productions the last suffix is the
 * outermost D, so the suffixes apply from the last to the first: in
 * int a[2][3], D is D1[3] with D1 = a[2], and a is "array of 2 array of 3
 * int".
 */
analysis_result semantic_analysis::declarator(SyntaxRef declaration,
                                              SyntaxElement d,
                                              qualified_type &type,
                                              declarator_meaning &m)
{
    using punct = preprocessing_op_or_punc;
    if (d.is_token()) {
        if (d.is(punct::ELLIPSIS)) {
            /* [dcl.decl]/1: noptr-abstract-pack-declarator is "...";
               [dcl.fct]/21: only in a parameter-declaration, which then
               declares a pack ([temp.param]/17 for a non-type template
               parameter) */
            if (!pack_declarator || m.pack)
                return not_supported_because(
                    declaration, "temp.variadic",
                    "an ellipsis in a declarator that takes no pack");
            m.pack = d.token();
            return analysis_result::well_formed;
        }
        if (!d.is_identifier())
            return not_supported_because(
                declaration, "dcl.decl",
                "a declarator-id that is no identifier");
        m.has_id = true;
        m.id = d.token();
        return analysis_result::well_formed;
    }
    SyntaxRef n = d;
    switch (d.kind()) {
    case syntax_kind::ptr_declarator:
    case syntax_kind::ptr_abstract_declarator: {
        /* ptr-operator ptr-declarator */
        if (!d[0].ptr_operator())
            return not_supported_because(
                n, "dcl.decl", "a pointer declarator with no pointer operator");
        analysis_result r = pointer_operator(d[0], type, m);
        if (r != analysis_result::well_formed || d.size() == 1)
            return r;
        if (d.size() != 2)
            return not_supported_because(
                n, "dcl.decl", "a pointer declarator with extra parts");
        return declarator(declaration, d[1], type, m);
    }
    case syntax_kind::parameters_and_qualifiers: {
        /* an abstract declarator that is only its parameters */
        analysis_result r = function(n, type);
        m.exceptions = function_exceptions;
        return r;
    }
    case syntax_kind::noptr_declarator:
    case syntax_kind::noptr_abstract_declarator:
        break;
    case syntax_kind::qualified_id: {
        /* [dcl.meaning]/1: a member of a class declared again, the
           declarator-id alone (a static data member's definition,
           [class.static.data]): class-name :: identifier */
        auto q = d.qualified_id();
        if (declarator_template_id && q.size() == 2 &&
            q.nested_name_specifier() &&
            q[1].is(syntax_kind::simple_template_id) &&
            q[1][0].is_identifier()) {
            /* [temp.expl.spec]/1: a variable template's specialization
               named by a qualified template-id */
            VTRY(r, declarator_qualifier(q.nested_name_specifier(), m));
            declarator_template_id = false;
            m.template_id = q[1];
            m.has_id = true;
            m.id = q[1][0].token();
            return analysis_result::well_formed;
        }
        if (q.size() != 2 || !q.nested_name_specifier() || !q.identifier())
            return not_supported_because(
                n, "dcl.meaning",
                "a qualified declarator-id that is no plain name");
        VTRY(r, declarator_qualifier(q.nested_name_specifier(), m));
        m.has_id = true;
        m.id = q.identifier().token();
        return analysis_result::well_formed;
    }
    case syntax_kind::abstract_declarator:
    case syntax_kind::declarator:
        return trailing_return(declaration, n, type, m);
    case syntax_kind::gnu_declarator: {
        /* [ext:gnu_asm_labels] declarator gnu-asm-label_opt
           gnu-attribute-specifier-seq_opt: the label is the symbol, one
           ordinary string-literal (concatenated or not) without escape
           sequences here */
        for (auto c : d.elements(1)) {
            if (c.gnu_attribute_specifier()) {
                VTRY(r, gnu_attribute_specifier(c, m));
                continue;
            }
            auto literal = c.gnu_asm_label().string_literal();
            if (c.size() != 4 || !literal)
                return not_supported_because(
                    n, "ext.gnu", "an asm label of unexpected shape");
            owned_buffer written;
            tokens.spelling(literal.token(), written.get());
            if (written.size() < 2 ||
                memchr(written.data(), '\\', written.size()))
                return not_supported_because(
                    n, "ext.gnu", "an asm label with an escape sequence");
            m.asm_label = literal.token();
        }
        return declarator(declaration, d[0], type, m);
    }
    case syntax_kind::operator_function_id:
        return operator_function_id(n, m);
    case syntax_kind::literal_operator_id:
        return literal_operator_id(n, m);
    case syntax_kind::conversion_function_id:
        /* [class.conv.fct]/1: the type is the declaration's
           (conversion_function_member) */
        m.has_id = true;
        m.id = SyntaxElement(d[0]).token();
        m.conversion_function = true;
        tokens.name_token(m.id, conversion_function_name());
        return analysis_result::well_formed;
    case syntax_kind::simple_template_id:
        /* [temp.expl.spec]/1: a specialization's template-id, the whole
           declarator (a variable template's) */
        if (!declarator_template_id || !d[0].is_identifier())
            return not_supported_because(
                n, syntax_kind_subclause(n.kind()),
                "a template-id declarator that is no specialization's");
        declarator_template_id = false;
        m.template_id = n;
        m.has_id = true;
        m.id = d[0].token();
        return analysis_result::well_formed;
    default:
        return not_supported_because(n, syntax_kind_subclause(n.kind()),
                                     "a declarator of this kind");
    }
    /* the head: ( ptr-declarator ) or the declarator-id, or none in an
       abstract declarator; then the suffixes */
    entity_index scope_before = current_scope;
    /* the scope a qualified declarator-id changes is back however this
       function returns */
    scoped_value in_qualifier(current_scope);
    uint32_t i = 0;
    bool has_head = false;
    SyntaxElement head = {};
    auto parts = NoptrDeclaratorParts(n);
    auto id = parts.declarator_id();
    if (d[0].is(punct::LEFT_PARENTHESIS)) {
        auto inner = parts.parenthesized();
        if (!inner)
            return not_supported_because(
                n, "dcl.decl",
                "empty or unexpected parentheses in a declarator");
        has_head = true;
        head = inner;
        i = 3;
        /* the suffixes are of the type the parenthesized declarator
           derives from (a pointer's or a pointer to member's function
           type, [dcl.mptr]/1), whose cv-qualifier-seq is not a member
           function's ([dcl.fct]/6); a bare parenthesized declarator-id
           like `T (min)() const` or `(operator int)() const` keeps the member's cv-qualifier-seq
           ([dcl.meaning]/6). */
        if (!inner.is_identifier() &&
            !inner.is(syntax_kind::operator_function_id,
                      syntax_kind::conversion_function_id,
                      syntax_kind::literal_operator_id,
                      syntax_kind::qualified_id))
            in_member_declarator = false;
    } else if (parts.ellipsis()) {
        /* [dcl.fct]/21: "A declarator-id or abstract-declarator
           containing an ellipsis shall only be used in a
           parameter-declaration.  When it is part of a
           parameter-declaration-clause, the parameter-declaration declares
           a function parameter pack" */
        if (!pack_declarator || m.pack)
            return not_supported_because(n, "temp.variadic",
                                         "an ellipsis here declaring no pack");
        m.pack = parts.ellipsis().token();
        i = 1;
        if (id.is_identifier()) {
            has_head = true;
            head = id;
            i = 2;
        }
    } else if (id.is_identifier()) {
        has_head = true;
        head = id;
        i = 1;
    } else if (declarator_template_id &&
               id.simple_template_id().template_name()) {
        /* [temp.expl.spec]/1, [temp.explicit]/3: a specialization's
           template-id (its template-name the declarator-id's name) */
        m.template_id = id;
        declarator_template_id = false;
        has_head = true;
        head = id[0];
        i = 1;
    } else if (declarator_template_id && id.is(syntax_kind::template_id) &&
               id.size() >= 3 && id[0].operator_function_id()) {
        /* [temp.names]/1, [temp.explicit]/3: a specialization of an
           operator function template, operator-function-id < arguments >
           (an operator-function-id is a template-name) */
        VTRY(r, operator_function_id(id[0].operator_function_id(), m));
        m.template_id = id;
        declarator_template_id = false;
        has_head = true;
        head = id[0];
        i = 1;
    } else if (id.operator_function_id() || id.literal_operator_id() ||
               id.conversion_function_id()) {
        /* [over.oper]/1, [over.literal]/1: an operator function's name */
        has_head = true;
        head = id;
        i = 1;
    } else if (auto q = id.qualified_id()) {
        /* [dcl.meaning]/1: "When the declarator-id is qualified, the
           declaration shall refer to a previously declared member of the
           class or namespace to which the qualifier refers": a
           nested-name-specifier that is one class-name of the global
           namespace */
        SyntaxElement name;
        if (q.size() == 2)
            name = q[1];
        if (auto dtor = name.destructor_type_id();
            q.size() == 2 && dtor.size() == 2 && dtor.identifier()) {
            /* [class.dtor]/1: ~ class-name */
            m.destructor = true;
            name = dtor.identifier();
        }
        /* [over.oper]/1: an operator function's name, X::operator@,
           or X::operator T (conversion-function-id), or X::f<A>
           (simple-template-id in an explicit specialization/instantiation) */
        bool operator_name = !m.destructor && (name.operator_function_id() ||
                                               name.conversion_function_id());
        bool template_name = !m.destructor && declarator_template_id &&
                             name.simple_template_id().template_name();
        /* X::operator@ < arguments >, a specialization of a member
           operator function template ([temp.names]/1) */
        bool operator_template = !m.destructor && declarator_template_id &&
                                 name.is(syntax_kind::template_id) &&
                                 name.size() >= 3 &&
                                 name[0].operator_function_id();
        if (q.size() != 2 || !q.nested_name_specifier() ||
            (!operator_name && !template_name && !operator_template &&
             !name.is_identifier()))
            return not_supported_because(
                q, "dcl.meaning",
                "a qualified declarator naming this kind of entity");
        VTRY(r, declarator_qualifier(q.nested_name_specifier(), m));
        if (m.destructor && !m.qualifier)
            return not_supported_because(
                q, "class.dtor", "a destructor qualified by a namespace");
        has_head = true;
        if (template_name || operator_template) {
            m.template_id = name;
            declarator_template_id = false;
            head = name[0];
        } else {
            head = name;
        }
        i = 1;
        /* the suffixes are the member's: a cv-qualifier-seq may follow one
           of a class */
        in_member_declarator = m.qualifier != 0;
        /* [basic.lookup.qual]/3: "In a declaration in which the declarator-id
           is a qualified-id, names used before the qualified-id being declared
           are looked up in the defining namespace scope; names following the
           qualified-id are looked up in the scope of the member's class or
           namespace.": the parameters are analysed in that scope (of a
           member template defined outside its class, [temp.mem]/1: the
           member's template-parameters' scope, whose enclosing scope is
           the class's, [temp.local]) */
        if (m.qualifier && entity_table[scope_before].enclosing == m.qualifier)
            current_scope = scope_before;
        else if (m.qualifier)
            current_scope = m.qualifier;
        else if (entity_table[scope_before].kind == entity::Kind::block_scope &&
                 entity_table[scope_before].enclosing == m.namespace_qualifier)
            /* (a friend template's: its template-parameters' scope) */
            current_scope = scope_before;
        else if (entity_table[scope_before].template_scope &&
                 is_namespace(entity_table[scope_before].enclosing)) {
            /* [basic.lookup.qual]/3: what follows a function template's
               namespace-qualified declarator-id is looked up in that
               namespace, behind the template-parameters: their scope
               is the namespace's inner one */
            entity_table[scope_before].enclosing = m.namespace_qualifier;
            current_scope = scope_before;
        } else
            current_scope = m.namespace_qualifier;
    } else if (auto u = id.destructor_type_id()) {
        /* [class.dtor]/1: ~ class-name, in its class */
        if (!in_member_declarator || u.size() != 2 || !u.identifier())
            return not_supported_because(
                id, "dcl.meaning",
                "a destructor name outside its member declaration");
        m.destructor = true;
        has_head = true;
        head = u.identifier();
        i = 1;
    }
    struct suffix {
        bool function;
        uint32_t child;
        bool has_bound;
    };
    owned_array<suffix> suffixes;
    while (i < d.size()) {
        auto c = d[i];
        if (c.gnu_attribute_specifier()) {
            VTRY(r, gnu_attribute_specifier(c, m));
            i++;
            continue;
        }
        if (c.is_attribute()) {
            if (attributes_without_effect(c)) {
                i++;
                continue;
            }
            if (m.alignas_allowed && alignments_only(c)) {
                /* [dcl.align]/1, [dcl.decl]/4: the alignment-specifiers
                   after the declarator-id appertain to the entity */
                owned_array<SyntaxElement> work;
                work.append(c);
                while (!work.empty()) {
                    SyntaxElement e = work.back();
                    work.resize(work.size() - 1);
                    if (e.is(syntax_kind::alignment_specifier)) {
                        uint64_t a = 0;
                        VTRY(ar,
                             alignment_specifier(e.alignment_specifier(), a));
                        if (a > m.aligned)
                            m.aligned = a;
                        m.alignas_suffix = true;
                        if (a > m.alignas_suffix_value)
                            m.alignas_suffix_value = a;
                    } else {
                        for (auto child : e.elements())
                            work.append(child);
                    }
                }
                i++;
                continue;
            }
            {
                /* [dcl.attr.grammar]/5: after the declarator-id the
                   attributes appertain to the entity declared;
                   [dcl.attr.noreturn]/1 noreturn to a function (GCC's
                   noreturn flag says the same) */
                GnuFlags flags;
                /* clang: "'fallthrough' attribute cannot be applied to a
                   declaration" */
                if (token_index t = statement_only_attribute(c.first_token(),
                                                             c.end_token()))
                    return ill_formed_at_token(
                        t, "this attribute cannot be applied to a declaration",
                        "dcl.attr");
                if (attributes_as_gnu(c, flags)) {
                    for (token_index t = c.first_token(); t < c.end_token();
                         t++)
                        if (standard_attribute_token(t, c.first_token(),
                                                     "noreturn"))
                            m.noreturn_suffix = t;
                    m.gnu_flags |= flags;
                    i++;
                    continue;
                }
            }
            return not_supported_because(
                n, "dcl.attr",
                "an attribute in a declarator that has an effect");
        }
        if (c.parameters_and_qualifiers()) {
            /* [ext:gnu_attributes] after the parameters */
            for (auto a : c.elements())
                if (a.is_node() && only_gnu_attributes(tree, a)) {
                    VTRY(r, gnu_attribute_specifier(a, m));
                }
            suffixes.append({.function = true, .child = i, .has_bound = false});
            i++;
        } else if (c.is(punct::LEFT_BRACKET)) {
            bool has_bound = d[i + 1] && !d[i + 1].is(punct::RIGHT_BRACKET);
            suffixes.append(
                {.function = false, .child = i + 1, .has_bound = has_bound});
            i += 2;
            if (has_bound)
                i++;
        } else {
            return not_supported_because(
                n, "dcl.decl", "an unexpected suffix in a declarator");
        }
    }
    for (size_t k = suffixes.size(); k-- > 0;) {
        const suffix &x = suffixes[k];
        analysis_result r;
        if (x.function) {
            scoped_value<bool> parameters(variable_length_declarator, false);
            scoped_value<bool> parameter_bounds(constant_bound_declarator,
                                                false);
            r = function(d[x.child], type);
            m.exceptions = function_exceptions;
        } else if (x.has_bound)
            r = array(n, d[x.child], type);
        else
            VTRY_SET(r, array(n, {}, type));
        /* a reference the suffix's operand was is no longer the
           declarator's outermost type */
        m.reference_made = false;
    }
    in_member_declarator = false;
    current_scope = scope_before;
    if (!has_head)
        return analysis_result::well_formed;
    analysis_result r = declarator(declaration, head, type, m);
    if (r == analysis_result::well_formed)
        implicitly_non_throwing(m, type);
    return r;
}

/* [except.spec]/8: "The exception specification for an implicitly-
   declared destructor, or a destructor without a noexcept-specifier, is
   potentially-throwing if and only if any of the destructors for any of its
   potentially constructed subobjects is potentially-throwing" (none is, of
   the classes analysed); /12: "A deallocation function with no explicit
   noexcept-specifier has a non-throwing exception specification."  The
   specification of either without one is non-throwing too, as is
   [ext:gnu_attributes] that of a function declared nothrow (clang's:
   compatible with noexcept). */
void semantic_analysis::implicitly_non_throwing(declarator_meaning &m,
                                                qualified_type &type)
{
    const struct type &f = type_table[type.unqualified()];
    bool deallocation = m.allocation == allocation_function::delete_ ||
                        m.allocation == allocation_function::delete_array;
    if (f.kind == type::Kind::function &&
        m.exceptions.allows == exception_specification::Allowance::implicit &&
        (deallocation || m.destructor || m.gnu_flags.has(GnuFlag::nothrow)))
        m.exceptions.allows = exception_specification::Allowance::none;
    if (f.kind == type::Kind::function && !f.non_throwing &&
        !m.exceptions.written && (deallocation || m.destructor) &&
        tokens.files.behavior.has(
            language_feature::exception_specification_in_type)) {
        owned_array<qualified_type> parameters;
        checked_span<const qualified_type> list =
            type_table.parameters(type.unqualified());
        for (uint32_t i = 0; i < f.parameter_count; i++)
            parameters.append(list[i]);
        type = qualified_type::make(
            type_table.function(
                f.operand, {parameters.data(), parameters.size()}, f.variadic,
                true, f.function_cv, f.function_ref),
            type.cv());
    }
}

} // namespace cplusplus
