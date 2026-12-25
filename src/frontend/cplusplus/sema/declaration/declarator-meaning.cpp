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
#include <algorithm>
#include "common/keep-extremum.h"

#include "common/int128.h"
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
QualifiedType SemanticAnalysis::add_cv(QualifiedType t, Qualifiers cv)
{
    if (!cv)
        return t;
    const struct Type record = type_table[t.unqualified()];
    switch (record.kind) {
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::Function:
        return t;
    case Type::Kind::Array:
        return QualifiedType::make(
            array_with_element(record, add_cv(record.operand, cv)), cv_none);
    default:
        return QualifiedType::make(t.unqualified(), t.cv() | cv);
    }
}

/*
 * A qualifier after a ptr-operator's * ([dcl.ptr]/1: "the cv-qualifiers
 * apply to the pointer"): const, volatile, [ext:gnu_restrict]'s __restrict
 * (C's restrict, [C11 6.7.3]/2: on a pointer type only) and
 * [ext:clang_nullability]'s keywords, which do not change the type.
 */
AnalysisResult SemanticAnalysis::pointer_qualifier(SyntaxRef op, TokenIndex t,
                                                   QualifiedType &type)
{
    switch (syntax_parser.extension_keyword_of(tokens[t])) {
    case ExtensionKeyword::Nullability:
        return AnalysisResult::WellFormed;
    case ExtensionKeyword::Unaligned:
        /* [ext:microsoft_unaligned] */
        type = add_cv(type, cv_unaligned);
        return AnalysisResult::WellFormed;
    case ExtensionKeyword::Restrict:
        /* (GCC's restricted reference: nothing of the type changes) */
        if (type_table[type.unqualified()].kind ==
                Type::Kind::LvalueReference ||
            type_table[type.unqualified()].kind == Type::Kind::RvalueReference)
            return AnalysisResult::WellFormed;
        if (type_table[type.unqualified()].kind != Type::Kind::Pointer)
            return not_supported_because(
                op, "ext.gnu", "restrict on a type that is no pointer");
        type = add_cv(type, cv_restrict);
        return AnalysisResult::WellFormed;
    case ExtensionKeyword::Atomic: {
        /* [ext:clang_atomic] T *_Atomic: the pointer made atomic, as
           _Atomic(T *) (C23 6.7.4.1/3); other cv-qualifiers stay on the
           atomic type.  A repeated qualifier is C's 6.7.3/5 (no effect). */
        Type::Kind k = type_table[type.unqualified()].kind;
        if (k == Type::Kind::Atomic)
            return AnalysisResult::WellFormed;
        /* (a pointer to member alike: A::*_Atomic) */
        if (k != Type::Kind::Pointer && k != Type::Kind::PointerToMember)
            return not_supported_because(
                op, "ext.clang",
                "a nullability or _Atomic qualifier on a non-pointer");
        QualifiedType value = QualifiedType::make(type.unqualified(), cv_none);
        VTRY(r, atomic_value_check(op, value));
        type = QualifiedType::make(type_table.atomic_of(value), type.cv());
        return AnalysisResult::WellFormed;
    }
    default:
        break;
    }
    StandardKeyword kw = syntax_parser.keyword_of(tokens[t]);
    if (kw == StandardKeyword::Const)
        type = add_cv(type, cv_const);
    else if (kw == StandardKeyword::Volatile)
        type = add_cv(type, cv_volatile);
    else
        return not_supported_because(
            op, "ext",
            "a pointer qualifier other than const, volatile or an extension");
    return AnalysisResult::WellFormed;
}

TypeIndex SemanticAnalysis::array_with_element(const struct Type &array,
                                               QualifiedType element)
{
    /* [ext:clang_vla] (a variable bound keeps its expression) */
    if (array.variable_bound)
        return type_table.array_of_variable_bound(element,
                                                  array.variable_bound);
    /* (a bound that names a template parameter keeps naming it) */
    if (array.entity)
        return type_table.array_of_parameter_bound(element, array.entity,
                                                   array.bound);
    if (array.bound_known)
        return type_table.array_of(element, array.bound);
    return type_table.array_of_unknown_bound_of(element);
}

/* [dcl.ref]/6: "If a typedef-name ... denotes a type TR that is a
   reference to a type T, an attempt to create the type lvalue reference to
   cv TR creates the type lvalue reference to T, while an attempt to create
   the type rvalue reference to cv TR creates the type TR." */
QualifiedType SemanticAnalysis::reference_to(QualifiedType type, bool rvalue)
{
    const struct Type referred = type_table[type.unqualified()];
    if (referred.kind == Type::Kind::LvalueReference ||
        referred.kind == Type::Kind::RvalueReference) {
        if (!rvalue)
            return QualifiedType::make(
                type_table.lvalue_reference_to(referred.operand), cv_none);
        return type;
    }
    if (rvalue)
        return QualifiedType::make(type_table.rvalue_reference_to(type),
                                   cv_none);
    return QualifiedType::make(type_table.lvalue_reference_to(type), cv_none);
}

/*
 * [dcl.ref]/1: "In a declaration T D where D has either of the forms
 *     & attribute-specifier-seq_opt D1
 *     && attribute-specifier-seq_opt D1
 * ... the type of the identifier of D is derived-declarator-type-list
 * reference to T."
 */
AnalysisResult SemanticAnalysis::reference(SyntaxRef at, bool rvalue,
                                           QualifiedType &type,
                                           DeclaratorMeaning &m)
{
    const struct Type referred = type_table[type.unqualified()];
    if (referred.kind == Type::Kind::LvalueReference ||
        referred.kind == Type::Kind::RvalueReference) {
        /* [dcl.ref]/5: "There shall be no references to references" */
        if (m.reference_made)
            return ill_formed(at, "there shall be no references to references",
                              "dcl.ref");
    }
    /* [dcl.ref]/1: "A declarator that specifies the type "reference to cv
       void" is ill-formed." (in a substitution, a deduction failure:
       [temp.deduct]/11.4) */
    if (referred.kind == Type::Kind::Fundamental &&
        referred.fundamental == FundamentalType::Void)
        return ill_formed(at,
                          "a declarator that specifies the type \"reference "
                          "to cv void\" is ill-formed",
                          "dcl.ref");
    type = reference_to(type, rvalue);
    m.reference_made = true;
    return AnalysisResult::WellFormed;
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
AnalysisResult SemanticAnalysis::pointer_operator(SyntaxRef op,
                                                  QualifiedType &type,
                                                  DeclaratorMeaning &m)
{
    using Punct = PreprocessingOpOrPunc;
    Optional<sema::Declared> member_class;
    TypeIndex member_dependent = 0;
    for (auto c : op.elements()) {
        if (c.gnu_attribute_specifier()) {
            /* [ext:gnu_attributes] void *__attribute__((malloc)) f(): the
               attributes after the * appertain to the declaration, as GCC
               takes them (<mm_malloc.h>) */
            VTRY(r, gnu_attribute_specifier(c, m));
            continue;
        }
        if (c.is_attribute() && c.is_node() && only_gnu_attributes(tree, c)) {
            /* a sequence of GNU attributes (void *__cdecl __attribute__((x))
               f()): each as above */
            for (auto a : c.elements()) {
                VTRY(r, gnu_attribute_specifier(a, m));
            }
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
                (is_namespace(declared_or_none(scope.entity)) ||
                 entity_table[scope.entity].kind == Entity::Kind::Enumeration))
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
                entity_table[scope.entity].kind != Entity::Kind::ClassType)
                return not_supported_because(op, "dcl.mptr",
                                             "a pointer to member of the "
                                             "global namespace or a non-class");
            member_class = declared_or_none(scope.entity);
            continue;
        }
        if (c.is(Punct::Star)) {
            /* [dcl.ref]/5: "There shall be ... no pointers to references." */
            Type::Kind k = type_table[type.unqualified()].kind;
            if (k == Type::Kind::LvalueReference ||
                k == Type::Kind::RvalueReference) {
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
                if (fundamental_of(type) == FundamentalType::Void)
                    return ill_formed(op,
                                      "a pointer to member shall not point "
                                      "to cv void",
                                      "dcl.mptr");
                if (member_dependent)
                    type = QualifiedType::make(
                        type_table.dependent_pointer_to_member(member_dependent,
                                                               type),
                        cv_none);
                else
                    type =
                        QualifiedType::make(type_table.pointer_to_member(
                                                index_of(member_class), type),
                                            cv_none);
                continue;
            }
            VTRY(r, misplaced_function_qualifiers(op, type, false));
            type = QualifiedType::make(type_table.pointer_to(type), cv_none);
        } else if (c.is(Punct::Caret)) {
            /* [ext:clang_blocks] only with -fblocks: clang's "blocks
               support disabled", after which the declaration goes on */
            if (!tokens.files.behavior.has(Extension::ClangBlocks)) {
                VTRY(r, recovered_error_at(op.first_token(),
                                           "a block pointer needs blocks "
                                           "support (-fblocks)",
                                           "ext.clang"));
            }
            /* [ext:clang_blocks] "a block pointer to function type"; clang
               rejects one to any other type */
            if (type_table[type.unqualified()].kind != Type::Kind::Function)
                return ill_formed(op,
                                  "a block pointer shall point to a function "
                                  "type",
                                  "ext.clang");
            type =
                QualifiedType::make(type_table.block_pointer_to(type), cv_none);
        } else if (c.is(Punct::Ampersand)) {
            VTRY(r, misplaced_function_qualifiers(op, type, false));
            VTRY_SET(r, reference(op, false, type, m));
        } else if (c.is(Punct::AmpersandAmpersand)) {
            /* [ext.clang] before C++11 an rvalue reference is an
               extension clang accepts with -Wc++11-extensions (an error
               with -pedantic-errors, after which it goes on): the same
               reference as in C++11 */
            if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
                !instantiation_depth) {
                VTRY(r, recoverable_extension_used(
                            DiagnosticId::SemaCxx11Extension,
                            SyntaxElement(c).token(), "rvalue references"));
            }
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
    return AnalysisResult::WellFormed;
}

/* [temp.dep.constexpr]/2: in a template's own declaration, the non-type
   template-parameter e names (0 if e is no such name) */
Optional<sema::DependentEntity>
SemanticAnalysis::value_parameter_named(SyntaxElement e)
{
    if (!e.is_token() || tokens[e.token()].kind != TokenKind::Identifier)
        return {};
    LookupResult x =
        lookup_unqualified(tokens.identifier(e.token()), LookupFilter::Any);
    Optional<sema::Declared> named = x.entity;
    if (!named)
        named = x.unknown_entity;
    if (named && entity_table[named.value()].kind == Entity::Kind::None &&
        entity_table[named.value()].template_record &&
        !entity_table[named.value()].held_by_template)
        return sema::DependentEntity{sema::indexed, index_of(named)};
    return {};
}

/* [temp.dep.constexpr]/2: the first non-type template-parameter an
   expression e (a node, not a bare name) names in a template's own
   declaration (0 if none); a name after "::", "." or "->" is a member's */
Optional<sema::DependentEntity>
SemanticAnalysis::value_parameter_in(SyntaxElement e)
{
    if (e.is_token())
        return {};
    SyntaxRef n = e;
    for (TokenIndex t = n.first_token(); t < n.end_token(); t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        if (t > n.first_token() &&
            tokens[t - 1].kind == TokenKind::OperatorOrPunctuator) {
            PreprocessingOpOrPunc op =
                preprocessing_op_or_punc_primary(tokens[t - 1].op_or_punc);
            if (op == PreprocessingOpOrPunc::ColonColon ||
                op == PreprocessingOpOrPunc::Dot ||
                op == PreprocessingOpOrPunc::Arrow)
                continue;
        }
        if (Optional<sema::DependentEntity> named =
                value_parameter_named(SyntaxElement::from_token(t)))
            return named;
    }
    return {};
}

/* [temp.dep.constexpr]/1-3: the first entity an expression e (a node)
   names that makes it value-dependent (dependent_entity_named: a type
   template-parameter, a function parameter of a dependent type; 0 if
   none); a name after "::", "." or "->" is a member's */
Optional<sema::DependentEntity>
SemanticAnalysis::dependent_entity_in(SyntaxElement e)
{
    if (e.is_token())
        return {};
    SyntaxRef n = e;
    for (TokenIndex t = n.first_token(); t < n.end_token(); t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        if (t > n.first_token() &&
            tokens[t - 1].kind == TokenKind::OperatorOrPunctuator) {
            PreprocessingOpOrPunc op =
                preprocessing_op_or_punc_primary(tokens[t - 1].op_or_punc);
            if (op == PreprocessingOpOrPunc::ColonColon ||
                op == PreprocessingOpOrPunc::Dot ||
                op == PreprocessingOpOrPunc::Arrow)
                continue;
        }
        if (Optional<sema::DependentEntity> named =
                dependent_entity_named(t, n.first_token()))
            return named;
    }
    return {};
}

/* [temp.over.link]/5: the node of tag and its operands, made once:
   equal operands, one index (never 0) */
uint32_t SemanticAnalysis::expression_node_make(uint32_t tag, uint64_t word,
                                                uint32_t a, uint32_t b)
{
    if (expression_nodes.empty()) {
        expression_nodes.append(
            StructureNode{.word = 0, .tag = 0, .a = 0, .b = 0});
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
        const StructureNode &n = expression_nodes[k];
        if (n.tag == tag && n.word == word && n.a == a && n.b == b)
            return k;
    }
    auto made = expression_nodes.size();
    expression_nodes.append(
        StructureNode{.word = word, .tag = tag, .a = a, .b = b});
    expression_node_slots[i] = made;
    if (expression_nodes.size() * 2 > expression_node_slots.size()) {
        size_t grown = expression_node_slots.size() * 2;
        expression_node_slots.resize(grown);
        for (size_t j = 0; j < grown; j++)
            expression_node_slots[j] = 0;
        for (uint32_t k = 1; k < expression_nodes.size(); k++) {
            const StructureNode &n = expression_nodes[k];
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
uint32_t SemanticAnalysis::size_of_parameter_structure(SyntaxRef n)
{
    if (!n.is(SyntaxKind::UnaryExpression) || n.size() != 4 ||
        !first_element(n.elements()).is_token() ||
        !first_element(n.elements(1))
             .is(PreprocessingOpOrPunc::LeftParenthesis))
        return 0;
    StructureTag tag = TagSizeofParameter;
    SyntaxElement keyword = first_element(n.elements());
    if (keyword.is(StandardKeyword::Alignof))
        tag = TagAlignofParameter;
    else if (!keyword.is(StandardKeyword::Sizeof))
        return 0;
    SyntaxElement operand = first_element(n.elements(2));
    while (operand.is_node() && SyntaxRef(operand).size() == 1)
        operand = first_element(SyntaxRef(operand).elements());
    if (!operand.is_token() ||
        tokens[operand.token()].kind != TokenKind::Identifier)
        return 0;
    LookupResult x = lookup_unqualified(tokens.identifier(operand.token()),
                                        LookupFilter::Any);
    Optional<sema::Declared> named = x.entity;
    if (!named)
        named = x.unknown_entity;
    if (!named || !entity_table[named].template_record ||
        entity_table[named].held_by_template)
        return 0;
    const struct Type &of = type_table[entity_table[named].type.unqualified()];
    if (of.kind != Type::Kind::TemplateParameter)
        return 0;
    return expression_node_make(tag, entity_table[of.entity].value, 0, 0);
}

/* [temp.over.link]/5: a type built of pointers, references and class
   templates' specializations on template parameters, those by their
   positions (0: another dependent type) */
uint32_t SemanticAnalysis::type_structure(QualifiedType t)
{
    const struct Type &r = type_table[t.unqualified()];
    uint32_t of = 0;
    if (r.kind == Type::Kind::TemplateParameter)
        of = expression_node_make(TagTypeParameter,
                                  entity_table[r.entity].value, 0, 0);
    else if (r.kind == Type::Kind::Pointer ||
             r.kind == Type::Kind::LvalueReference ||
             r.kind == Type::Kind::RvalueReference)
        of = type_structure(r.operand);
    else if (r.kind == Type::Kind::Dependent &&
             entity_table[r.entity].instantiation &&
             !template_template_parameter(
                 specialized_template(r.entity).value())) {
        uint32_t arguments = 0;
        for (uint32_t i = specialization_argument_count(declared_of(r.entity));
             i > 0; i--) {
            const TemplateArgument a =
                specialization_template_argument(declared_of(r.entity), i - 1);
            uint32_t argument = 0;
            if (a.kind != TemplateArgument::KindT::Type)
                return 0;
            if (depends_on_template_parameter(a.type))
                argument = type_structure(a.type);
            else
                argument = expression_node_make(
                    TagDerivedType,
                    static_cast<uint64_t>(a.type.unqualified().index()) << 32 |
                        a.type.cv().raw(),
                    0, 0);
            if (!argument)
                return 0;
            arguments =
                expression_node_make(TagChildren, 0, argument, arguments);
        }
        of = expression_node_make(
            TagEntity, 0, index_of(specialized_template(r.entity)).index(),
            arguments);
    }
    if (!of || (r.kind == Type::Kind::TemplateParameter && !t.cv()))
        return of;
    return expression_node_make(
        TagDerivedType, static_cast<uint64_t>(r.kind) << 8 | t.cv().raw(), of,
        0);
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
uint32_t SemanticAnalysis::expression_structure(SyntaxElement e)
{
    while (e.is_node() && SyntaxRef(e).size() == 1)
        e = first_element(SyntaxRef(e).elements());
    if (!e)
        return expression_node_make(TagNone, 0, 0, 0);
    if (e.is_node()) {
        SyntaxRef n = e;
        if (uint32_t sized = size_of_parameter_structure(n))
            return sized;
        uint32_t children = 0;
        OwnedArray<SyntaxElement> parts;
        for (SyntaxElement part : n.elements())
            parts.append(part);
        while (!parts.empty()) {
            children = expression_node_make(
                TagChildren, 0, expression_structure(parts.back()), children);
            parts.resize(parts.size() - 1);
        }
        return expression_node_make(TagNode, static_cast<uint64_t>(n.kind()),
                                    children, 0);
    }
    TokenIndex t = e.token();
    const Token &k = tokens[t];
    if (k.kind == TokenKind::Identifier) {
        uint32_t identifier = tokens.identifier(t);
        if (t > 0 && tokens[t - 1].kind == TokenKind::OperatorOrPunctuator) {
            PreprocessingOpOrPunc op =
                preprocessing_op_or_punc_primary(tokens[t - 1].op_or_punc);
            if (op == PreprocessingOpOrPunc::ColonColon ||
                op == PreprocessingOpOrPunc::Dot ||
                op == PreprocessingOpOrPunc::Arrow)
                return expression_node_make(TagIdentifier, 0, identifier, 0);
        }
        if (Optional<sema::DependentEntity> named = value_parameter_named(e))
            return expression_node_make(TagParameter, entity_table[named].value,
                                        0, 0);
        LookupResult x = lookup_unqualified(identifier, LookupFilter::Any);
        /* (an alias template's parameter bound to a type of the declaration
           using it: that type, its template parameters by their positions,
           as the other declaration's are, [temp.over.link]/5) */
        if (x.entity &&
            entity_table[x.entity].kind == Entity::Kind::TypedefName &&
            depends_on_template_parameter(entity_table[x.entity].type))
            if (uint32_t bound = type_structure(entity_table[x.entity].type))
                return bound;
        if (x.entity && !entity_table[x.entity].instantiation &&
            !entity_table[x.entity].template_record)
            return expression_node_make(TagEntity, 0,
                                        index_of(x.entity).index(), 0);
        /* (a template's own type parameter, T::v: by its position, as a
           non-type parameter's, [temp.over.link]/6) */
        if (x.entity && entity_table[x.entity].template_record &&
            !entity_table[x.entity].held_by_template) {
            const struct Type &of =
                type_table[entity_table[x.entity].type.unqualified()];
            if (of.kind == Type::Kind::TemplateParameter)
                return expression_node_make(
                    TagTypeParameter, entity_table[of.entity].value, 0, 0);
        }
        /* (a member of a class template's instantiation, to<N> of
           variant<int, char>, and its pack: another one in each) */
        uint64_t instantiated = 0;
        Optional<sema::Declared> named = x.entity;
        if (!named)
            named = x.unknown_entity;
        if (named && is_class_entity(entity_table[named].enclosing) &&
            entity_table[entity_table[named].enclosing].instantiation)
            instantiated = entity_table[named].enclosing.index().index();
        if (Optional<sema::Pack> pack = find_pack(identifier)) {
            const Entity &p = entity_table[pack];
            bool dependent = false;
            for (sema::Declared element :
                 pack_elements.run(p.value, p.member_count))
                dependent |=
                    depends_on_template_parameter(entity_table[element].type) ||
                    entity_table[element].kind == Entity::Kind::DependentValue;
            /* (its elements, not the pack: the same arguments bind another
               pack in each use of an alias template) */
            uint32_t elements = 0;
            if (!dependent)
                for (sema::Declared element :
                     pack_elements.run(p.value, p.member_count)) {
                    const Entity &y = entity_table[element];
                    uint32_t what = expression_node_make(
                        TagDerivedType, static_cast<uint64_t>(y.value),
                        y.type.unqualified().index(), y.type.cv().raw());
                    elements =
                        expression_node_make(TagChildren, 0, what, elements);
                }
            if (!dependent)
                instantiated =
                    static_cast<uint64_t>(elements) << 32 | p.member_count;
        }
        return expression_node_make(TagIdentifier, instantiated, identifier, 0);
    }
    if (k.literal != LiteralKind::None) {
        const LiteralValue &v = tokens.files.value_of(k);
        uint32_t floating = 0;
        if (k.literal == LiteralKind::FloatingPointLiteral)
            floating = expression_node_make(
                TagFloating, v.floating_bits_low,
                static_cast<uint32_t>(v.floating_bits_high),
                static_cast<uint32_t>(v.floating_bits_high >> 32));
        else if (k.literal == LiteralKind::StringLiteral ||
                 k.literal == LiteralKind::UserDefinedLiteral)
            floating = expression_node_make(TagToken, t.index(), 0, 0);
        return expression_node_make(
            TagLiteral + static_cast<uint32_t>(k.literal), v.value,
            static_cast<uint32_t>(k.type()), floating);
    }
    return expression_node_make(
        TagToken,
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
AnalysisResult SemanticAnalysis::array(SyntaxRef at, SyntaxElement bound,
                                       QualifiedType &type)
{
    /* [dcl.array]/4: "U is called the array element type; this type shall
       not be a placeholder type, a reference type, a function type, an
       array of unknown bound, or cv void." */
    const struct Type element = type_table[type.unqualified()];
    const char *rule = "the array element type shall not be a reference "
                       "type, a function type, an array of unknown bound, or "
                       "cv void";
    if (element.kind == Type::Kind::LvalueReference ||
        element.kind == Type::Kind::RvalueReference ||
        element.kind == Type::Kind::Function ||
        (element.kind == Type::Kind::Array && !element.bound_known) ||
        (element.kind == Type::Kind::Fundamental &&
         element.fundamental == FundamentalType::Void))
        return ill_formed(at, rule, "dcl.array");
    /* an array of an abstract class: ill-formed before C++20 (C++17's
       [dcl.array]/1: "T ... shall not be ... an abstract class type"),
       where clang still reports it */
    if (abstract_class(type)) {
        /* [impl.clang] declared all the same, as above */
        AnalysisResult checked =
            access_error(at, "an array of an abstract class", "class.abstract");
        if (checked != AnalysisResult::WellFormed)
            return checked;
    }
    /* [ext:clang_vla] an array of variable length arrays: not analysed */
    if (has_variable_bound(type))
        return not_supported_because(at, "dcl.array",
                                     "an array of variable length arrays");
    if (!bound) {
        type = QualifiedType::make(type_table.array_of_unknown_bound_of(type),
                                   cv_none);
        return AnalysisResult::WellFormed;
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
    if (Optional<sema::DependentEntity> named = value_parameter_named(bound)) {
        /* (a parameter of a type template-parameter's type, T i: deduction
           gives T std::size_t, [temp.deduct.type]/20) */
        if (!is_integral(entity_table[named].type) &&
            type_table[entity_table[named].type.unqualified()].kind !=
                Type::Kind::TemplateParameter)
            return not_supported_because(
                at, "temp.dep.constexpr",
                "an array bound parameter that is not integral");
        type = QualifiedType::make(
            type_table.array_of_parameter_bound(type, named.value().index()),
            cv_none);
        return AnalysisResult::WellFormed;
    }
    /* ... and an expression of one (T (&)[N + 1]) is value-dependent too
       ([temp.dep.constexpr]/2): the type records the parameter and the
       expression's structure (expression_structure; a non-deduced context,
       [temp.deduct.type]/5.3); each instantiation analyses the declarator
       again */
    Optional<sema::DependentEntity> depended = value_parameter_in(bound);
    /* ... as is one whose value depends on a type ([temp.dep.constexpr]/2's
       sizeof and alignof of a dependent type-id): char p[sizeof(T)] */
    if (!depended)
        depended = dependent_entity_in(bound);
    /* ... or an alias template's parameter bound to a value-dependent
       argument (template <int V> using Z = int[V]; Z<sizeof(T)>) */
    if (!depended && bound.is_token() &&
        tokens[bound.token()].kind == TokenKind::Identifier) {
        Optional<sema::DependentEntity> named =
            dependent_entity_named(bound.token(), bound.token());
        if (named && entity_table[named].kind == Entity::Kind::DependentValue)
            depended = named;
    }
    if (depended) {
        type = QualifiedType::make(
            type_table.array_of_parameter_bound(type, depended.value().index(),
                                                expression_structure(bound)),
            cv_none);
        return AnalysisResult::WellFormed;
    }
    ExpressionMeaning m;
    /* [ext:clang_vla] whether the bound may be a run-time value; the
       bound's own declarators (a lambda's, a cast's) may not */
    bool run_time_allowed = variable_length_declarator;
    bool constant_required = constant_bound_declarator;
    bool initialized_array = initialized_declarator;
    ScopedValue<bool> inner(variable_length_declarator, false);
    ScopedValue<bool> inner_initialized(initialized_declarator, false);
    ScopedValue<bool> inner_constant(constant_bound_declarator, false);
    bool outer_bound_context = array_bound_context;
    array_bound_context = true;
    AnalysisResult analysed_bound = expression(bound, m);
    array_bound_context = outer_bound_context;
    VTRY(r, analysed_bound);
    VTRY_SET(r, operand_value(at, m));
    /* [expr.const]/10: an integral promotion of an unscoped
       enumeration */
    promote_enumeration(m);
    /* [expr.const]/8: a class object is contextually implicitly converted
       to an integral or unscoped enumeration type */
    if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType) {
        VTRY_SET(r, switch_class_condition(at, m, false));
        promote_enumeration(m);
    }
    const struct Type of_bound = type_table[m.type.unqualified()];
    if (of_bound.kind == Type::Kind::Enumeration) {
        auto en = enumeration_of(m.type);
        if (en && en->scoped())
            return ill_formed(at,
                              "the constant-expression shall be a converted "
                              "constant expression of type std::size_t",
                              "dcl.array");
    }
    if (of_bound.kind == Type::Kind::Enumeration ||
        of_bound.kind == Type::Kind::ClassType ||
        of_bound.kind == Type::Kind::None)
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
    Constness fold = Constness::Unknown;
    /* [ext:clang_vla] one that reads nothing clang folds where no array may
       be variable, "variable length array folded to constant array as an
       extension"; an automatic variable's stays variable unless an
       initializer needs it constant */
    if (!constant && m.node && !depends_on_run_time_state(m.node)) {
        ConstantValue folded;
        fold = fold_constant(m.node, folded);
        if (fold == Constness::Constant &&
            (!run_time_allowed || initialized_array)) {
            evaluated_meaning(m, folded);
            constant = true;
            VTRY_SET(r, extension_used(DiagnosticId::SemaFoldedArrayBound,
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
        SemanticIndex read = m.node;
        while (read && semantics[read].kind == SemanticNode::Kind::Conversion)
            read =
                semantics[read].as<SemanticNode::Kind::Conversion>().operand();
        bool automatic_read =
            read && semantics[read].kind == SemanticNode::Kind::Entity &&
            semantics[read].as<SemanticNode::Kind::Entity>().entity() &&
            semantics[read].declared_a().entity().kind ==
                Entity::Kind::Variable &&
            semantics[read].declared_a().entity().automatic &&
            !semantics[read].declared_a().entity().constexpr_;
        if (constant_required && !instantiation_depth &&
            ((evaluation_trace.not_constant_certain &&
              not_constant_by_variable_read()) ||
             automatic_read || fold == Constness::NotConstant))
            return ill_formed(at,
                              "the constant-expression shall be a converted "
                              "constant expression of type std::size_t",
                              "dcl.array");
        /* [impl.clang] where no array may be variable, a bound that reads
           nothing and that the fold proved not constant is no bound clang
           folds either ("array size is not a constant expression") */
        if (!run_time_allowed && fold == Constness::NotConstant &&
            !instantiation_depth)
            return ill_formed(at,
                              "the constant-expression shall be a converted "
                              "constant expression of type std::size_t",
                              "dcl.array");
        if (template_parameter_declarator && m.node && !instantiation_depth)
            return ill_formed(at,
                              "a non-type template parameter is of a "
                              "variably modified type",
                              "temp.param");
        /* [ext:clang_vla] one that reads nothing and that the fold proved
           not constant is a variable length array's bound too */
        if (!run_time_allowed || !m.node ||
            (!depends_on_run_time_state(m.node) && fold == Constness::Unknown))
            return not_supported_because(
                at, "expr.const",
                "a non-constant array bound where none may be variable");
        if (has_variable_bound(type))
            return not_supported_because(
                at, "dcl.array", "a multidimensional variable length array");
        VTRY_SET(r, extension_used(DiagnosticId::SemaVariableLengthArray,
                                   at.first_token()));
        type = QualifiedType::make(
            type_table.array_of_variable_bound(type, m.node), cv_none);
        return AnalysisResult::WellFormed;
    }
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    FundamentalType f = fundamental_of(m.type);
    common::Int128 value = integer_value(b, f, m.value);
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
    bool too_large = value >= (static_cast<common::Int128>(1) << 61);
    if (!too_large && value >= (1 << 24))
        too_large = value * static_cast<common::Int128>(size_of_type(type)) >=
                    (static_cast<common::Int128>(1) << 61);
    if (too_large)
        return ill_formed(bound, "an array of this many bytes is too large",
                          "dcl.array");
    /* "N shall be greater than zero": zero is clang's extension */
    if (!value) {
        VTRY_SET(r, extension_used(DiagnosticId::SemaZeroLengthArray,
                                   at.first_token()));
    }
    type = QualifiedType::make(
        type_table.array_of(type, static_cast<uint64_t>(value)), cv_none);
    return AnalysisResult::WellFormed;
}

/*
 * [ext:clang_vla] whether the value of the expression node n can differ
 * from one execution to the next: it reads an object, calls a function or
 * modifies something.  One that does not and is no constant expression is
 * one clang folds as an extension ((unsigned long)(int *)0 + 1), not a
 * variable length array's bound.
 */
bool SemanticAnalysis::depends_on_run_time_state(SemanticIndex n) const
{
    const SemanticNode &x = semantics[n];
    switch (x.kind) {
    case SemanticNode::Kind::Constant:
    case SemanticNode::Kind::Entity:
        return false;
    case SemanticNode::Kind::Conversion:
        if (x.conversion() == ConversionKind::LvalueToRvalue) {
            /* [impl.clang] a fold reads a static const integral variable's
               initializer (one not a constant expression where it appeared) */
            const SemanticNode &read =
                semantics[x.as<SemanticNode::Kind::Conversion>().operand()];
            if (read.kind != SemanticNode::Kind::Entity ||
                !read.as<SemanticNode::Kind::Entity>().entity())
                return true;
            const sema::Declared v_handle = read.declared_a();
            const Entity &v = v_handle.entity();
            return v.kind != Entity::Kind::Variable || v.automatic ||
                   !v.definition || !v.type.cv().has(cv_const) ||
                   v.type.cv().has(cv_volatile) || !is_integral(v.type);
        }
        return depends_on_run_time_state(
            x.as<SemanticNode::Kind::Conversion>().operand());
    case SemanticNode::Kind::Unary:
    case SemanticNode::Kind::Address:
    case SemanticNode::Kind::Member:
        return depends_on_run_time_state(x.children()[0]);
    /* (what designates reads nothing; its pointer operand is read) */
    case SemanticNode::Kind::Indirection:
        return depends_on_run_time_state(
            x.as<SemanticNode::Kind::Indirection>().operand());
    case SemanticNode::Kind::Binary:
    case SemanticNode::Kind::LogicalAnd:
    case SemanticNode::Kind::LogicalOr:
    case SemanticNode::Kind::Comma:
    case SemanticNode::Kind::Subscript:
        return depends_on_run_time_state(x.children()[0]) ||
               depends_on_run_time_state(x.children()[1]);
    case SemanticNode::Kind::Conditional:
        return depends_on_run_time_state(
                   x.as<SemanticNode::Kind::Conditional>().condition()) ||
               depends_on_run_time_state(
                   x.as<SemanticNode::Kind::Conditional>().when_true()) ||
               depends_on_run_time_state(
                   x.as<SemanticNode::Kind::Conditional>().when_false());
    case SemanticNode::Kind::Call: {
        auto call_node = x.as<SemanticNode::Kind::Call>();
        /* a call of a function that is neither constexpr nor a builtin
           clang folds: its value is the run's */
        SemanticIndex callee = call_node.callee();
        if (semantics[callee].kind == SemanticNode::Kind::Conversion &&
            semantics[callee].conversion() == ConversionKind::FunctionToPointer)
            callee = semantics[callee]
                         .as<SemanticNode::Kind::Conversion>()
                         .operand();
        if (semantics[callee].kind == SemanticNode::Kind::Entity &&
            semantics[callee].as<SemanticNode::Kind::Entity>().entity()) {
            const sema::Declared f_handle = semantics[callee].declared_a();
            const Entity &f = f_handle.entity();
            if (f.kind == Entity::Kind::Function && !f.constexpr_ &&
                !(f.gnu_flags &
                  (GnuFlag::CompilerBuiltin | GnuFlag::LibraryFunction)))
                return true;
        }
        if (depends_on_run_time_state(call_node.callee()))
            return true;
        if (call_node.object() && depends_on_run_time_state(call_node.object()))
            return true;
        NodeList args = semantics.nodes(call_node.arguments_first());
        for (uint32_t i = 0; i < call_node.arguments_count(); i++)
            if (depends_on_run_time_state(args[i]))
                return true;
        return false;
    }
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
AnalysisResult SemanticAnalysis::variable_length_declaration(
    SyntaxRef declaration, QualifiedType type, bool permitted, bool initialized,
    bool typedef_)
{
    Type::Kind outer = type_table[type.unqualified()].kind;
    /* [impl.clang] "variably-modified type cannot be used in a constexpr
       function", for a typedef */
    if (typedef_ && function_state.active && function_state.function &&
        function_state.function.value().constexpr_function())
        return ill_formed(declaration,
                          "a variably modified type is not used in a "
                          "constexpr function",
                          "ext.clang");
    if (permitted && (typedef_ || outer == Type::Kind::Pointer))
        return AnalysisResult::WellFormed;
    if (!permitted || !variable_length_array(type))
        return not_supported_because(
            declaration, "dcl.array",
            "a variable length array in this kind of declaration");
    if (initialized)
        return ill_formed(declaration,
                          "a variable length array shall not be initialized",
                          "ext.clang");
    if (function_state.active)
        function_state.variable_length = true;
    QualifiedType element = type_table[type.unqualified()].operand;
    if (!size_of_type(element) || has_variable_bound(element))
        return not_supported_because(
            declaration, "dcl.array",
            "a variable length array of this element type");
    Optional<sema::Class> record = element_class(element);
    if (record) {
        /* the elements would be constructed and destroyed in a loop at
           run time */
        if ((!record || !record->declared()) || destroys(record.value()) ||
            (record->has_constructors() && !record->constructs_nothing()))
            return not_supported_because(
                declaration, "dcl.init",
                "a variable length array of a non-trivial class");
    }
    /* [dcl.constexpr]/3 (C++20): a constexpr function's body has no
       "definition of a variable of non-literal type", which a variable
       length array is ([impl.clang]: "variable of non-literal type
       'int[n]' cannot be defined in a constexpr function before C++23");
       P2242R3 lifted the rule in C++23 */
    if (function_state.function &&
        function_state.function.value().constexpr_function() &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus23)
        return ill_formed(declaration,
                          "a variable of non-literal type is defined in a "
                          "constexpr function",
                          "dcl.constexpr");
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.meaning]/1: "A declarator contains exactly one declarator-id; it
 * names the entity that is declared."  The declarator-id of d when it is an
 * identifier, without analysing the rest of d: a template-id's template
 * name, an operator's first token (operator), 0 for a qualified-id, a
 * destructor's ~ class-name or none (DeclaratorParts).
 */
TokenIndex SemanticAnalysis::declarator_id(SyntaxElement d) const
{
    SyntaxElement id = DeclaratorParts(d).id;
    if (id.is_identifier())
        return id.token();
    if (id.is(SyntaxKind::SimpleTemplateId)) {
        if (first_element(id.elements()).is_identifier())
            return first_element(id.elements()).token();
        return 0;
    }
    if (id.is(SyntaxKind::OperatorFunctionId, SyntaxKind::LiteralOperatorId,
              SyntaxKind::ConversionFunctionId))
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
    if (d.function_definition() || d.is(SyntaxKind::DeductionGuide))
        return true;
    /* (a friend function template's: a member-declaration, [temp.friend]) */
    if (!d.simple_declaration() && !d.is(SyntaxKind::MemberDeclaration))
        return false;
    for (auto c : d.elements())
        if (c.is(SyntaxKind::InitDeclaratorList, SyntaxKind::InitDeclarator,
                 SyntaxKind::Declarator, SyntaxKind::NoptrDeclarator,
                 SyntaxKind::PtrDeclarator))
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
bool SemanticAnalysis::qualified_or_qualifier(TokenIndex t, TokenIndex first,
                                              TokenIndex end) const
{
    auto punctuator = [&](TokenIndex at, PreprocessingOpOrPunc op) {
        const Token &x = tokens[at];
        return x.kind == TokenKind::OperatorOrPunctuator &&
               preprocessing_op_or_punc_primary(x.op_or_punc) == op;
    };
    if (t > first) {
        TokenIndex before{t.index() - 1};
        if (punctuator(before, PreprocessingOpOrPunc::ColonColon) ||
            punctuator(before, PreprocessingOpOrPunc::Tilde))
            return true;
    }
    TokenIndex next = t;
    next++;
    if (next < end && punctuator(next, PreprocessingOpOrPunc::Less)) {
        int angles = 0;
        for (; next < end; next++) {
            if (punctuator(next, PreprocessingOpOrPunc::Less))
                angles++;
            else if (punctuator(next, PreprocessingOpOrPunc::Greater))
                angles--;
            else if (punctuator(next, PreprocessingOpOrPunc::GreaterGreater))
                angles -= 2;
            if (angles <= 0)
                break;
        }
        if (next < end)
            next++;
    }
    return next < end && punctuator(next, PreprocessingOpOrPunc::ColonColon);
}

/*
 * [dcl.enum]/1: "Its name becomes an enum-name within its scope", also of
 * an enum-specifier analysis gave up in before it declared the
 * enumeration (at its enum-base): the name is held, so that a lookup of it
 * does not find an enumeration of an enclosing scope, and one an
 * opaque-enum-declaration declared before has enumerators not known (no
 * underlying type, as enum_specifier leaves a definition it gave up in).
 */
void SemanticAnalysis::hold_enum_name(SyntaxRef declaration)
{
    if (!declaration.is(SyntaxKind::SimpleDeclaration))
        return;
    for (SyntaxElement part : declaration.elements()) {
        if (!part.is(SyntaxKind::DeclSpecifierSeq))
            continue;
        for (SyntaxElement spec : part.elements()) {
            if (!spec.is(SyntaxKind::EnumSpecifier) || !spec.size() ||
                !first_element(spec.elements()).is(SyntaxKind::EnumHead))
                continue;
            for (SyntaxElement c : first_element(spec.elements()).elements()) {
                if (!c.is_identifier())
                    continue;
                uint32_t name = tokens.identifier(c.token());
                Optional<sema::Declared> found =
                    scope_at(current_scope).bound(name);
                if (!found) {
                    sema::Declared e = new_held_name(name, current_scope);
                    entity_table.bind(current_scope, name, e);
                    note_held(e);
                } else if (auto enumeration = as_enumeration(found)) {
                    if (!enumeration->defined())
                        declaring(enumeration.value()).abandon();
                }
            }
        }
    }
}

/* [dcl.meaning]/1: the operator keyword at t, from first on, is
   qualified (A::operator X, T::template operator+): it names an operator
   function or conversion function declared elsewhere, and declares none */
bool SemanticAnalysis::qualified_operator(TokenIndex first, TokenIndex t) const
{
    if (t == first)
        return false;
    TokenIndex before = t - 1;
    if (tokens[before].kind == TokenKind::Keyword &&
        syntax_parser.keyword_of(tokens[before]) == StandardKeyword::Template) {
        if (before == first)
            return false;
        before--;
    }
    return is_operator(tokens[before], PreprocessingOpOrPunc::ColonColon);
}

/*
 * A declaration not analysed (unsupported or not parsed) still declares
 * its names, and a later declaration of one of them is a redeclaration whose
 * meaning depends on this one ([basic.link]/11, [dcl.stc]/6 ...): the names
 * found are bound to an entity of no kind, which makes such a declaration
 * unsupported too.
 */
void SemanticAnalysis::hold_names(SyntaxRef declaration)
{
    OwnedArray<TokenIndex> ids;
    /* [over.oper]/1: an operator function, or a conversion function, it
       may declare: the meaning of operators on classes and enumerations is
       not known from now on */
    /* (a function's body declares none that outlives it) */
    TokenIndex end = declaration.end_token();
    if (declaration.is(SyntaxKind::FunctionDefinition))
        for (auto c : declaration.elements())
            if (c.is(SyntaxKind::FunctionBody))
                end = c.first_token();
    for (TokenIndex t = declaration.first_token(); t < end; t++) {
        if (tokens[t].kind != TokenKind::Keyword ||
            syntax_parser.keyword_of(tokens[t]) != StandardKeyword::Operator ||
            qualified_operator(declaration.first_token(), t))
            continue;
        /* [class.conv.fct]/1: a conversion function is a member, which an
           unqualified conversion-function-id declares in the body of a
           class the declaration defines (one concerning objects of that
           class alone, whose name the declaration holds too) or nowhere
           (a conversion type that is a name or a keyword, no class or
           enumeration it may define) */
        StandardKeyword next = StandardKeyword::None;
        if (t + 1 < end && tokens[t + 1].kind == TokenKind::Keyword)
            next = syntax_parser.keyword_of(tokens[t + 1]);
        bool conversion_type =
            t + 1 < end && (tokens[t + 1].kind == TokenKind::Identifier ||
                            tokens[t + 1].kind == TokenKind::Keyword);
        switch (next) {
        case StandardKeyword::New:
        case StandardKeyword::Delete:
        case StandardKeyword::CoAwait:
        case StandardKeyword::Class:
        case StandardKeyword::Struct:
        case StandardKeyword::Union:
        case StandardKeyword::Enum:
            conversion_type = false;
            break;
        default:
            break;
        }
        /* [impl.clang] an operator declared ill-formed is none: clang
           drops it from overload resolution */
        if (conversion_type || hold_ill_formed)
            continue;
        operators_held = true;
        if (t + 1 < end &&
            tokens[t + 1].kind == TokenKind::OperatorOrPunctuator)
            operators_held_symbols.append(
                preprocessing_op_or_punc_primary(tokens[t + 1].op_or_punc));
        else
            operators_held_any = true;
        if (!hold_ill_formed && !only_erroneous(declaration))
            operators_held_unknown = true;
        if (!operators_held_at) {
            operators_held_at = t;
            operators_holder = declaration;
        }
    }
    if (declaration.is(SyntaxKind::LinkageSpecification)) {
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
        if (!declaration.is(SyntaxKind::ExplicitSpecialization))
            return;
        SyntaxElement id = DeclaratorParts(d).id;
        if (!id || id.is_token())
            return;
        TokenIndex first = id.first_token();
        TokenIndex next = first;
        next++;
        if (tokens[first].kind == TokenKind::Identifier &&
            next < id.end_token() &&
            is_operator(tokens[next], PreprocessingOpOrPunc::Less))
            ids.append(first);
    };
    /* the declarator-ids of a simple-declaration or function-definition */
    auto declarator_ids = [&](SyntaxRef d) {
        for (auto c : d.elements()) {
            if (c.init_declarators()) {
                for (auto i : c.elements()) {
                    name_operator_declarator(i);
                    TokenIndex id = declarator_id(i);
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
                TokenIndex id = declarator_id(c);
                ids.append(id);
                if (!id)
                    hold_specialized_class(c);
            }
        }
    };
    bool by_declarator =
        parsed_completely(declaration) &&
        (declaration.is(SyntaxKind::SimpleDeclaration,
                        SyntaxKind::FunctionDefinition, SyntaxKind::Condition));
    /* [dcl.fct.def.general]/1: a function-definition whose body is not
       parsed still has its decl-specifier-seq and declarator: it declares
       the declarator-id and only uses the names of the rest (a return
       type) */
    auto function_head_parsed = [&](SyntaxRef f) {
        for (auto c : f.elements())
            if (c.is_node() &&
                !c.is(SyntaxKind::FunctionBody, SyntaxKind::FunctionTryBlock) &&
                !parsed_completely(c))
                return false;
        return true;
    };
    if (!by_declarator && declaration.is(SyntaxKind::FunctionDefinition))
        by_declarator = function_head_parsed(declaration);
    /* the same for a function template's definition: its template-head
       and declarator parsed, its body not (a _BitInt type in it): the
       declarator-id is what it declares, not the names its return type
       uses (size_t) */
    bool template_head_declares = false;
    bool headed = declaration.is(SyntaxKind::TemplateDeclaration,
                                 SyntaxKind::ExplicitSpecialization);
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
            if (!part.is(SyntaxKind::DeclSpecifierSeq))
                continue;
            for (SyntaxElement spec : part.elements()) {
                if (spec.is(SyntaxKind::ElaboratedTypeSpecifier) &&
                    spec.size()) {
                    SyntaxElement name = last_element(spec.elements());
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
                if (!spec.is(SyntaxKind::ClassSpecifier) || !spec.size())
                    continue;
                SyntaxElement name =
                    class_head_name(first_element(spec.elements()));
                /* [class.mem]: a member class (template) defined outside its
                   class (S<T>::X) declares a name of that class's scope, not
                   this one: it holds none; an explicit or partial
                   specialization of one (not analysed) holds the class's
                   name, for what the member is then is not known */
                if (!specializes && name.is_node() &&
                    name.qualified_class_head_name() && name.size() == 2 &&
                    last_element(name.elements()).is_identifier()) {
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
    if (declaration.is(SyntaxKind::UsingDirective)) {
        /* [namespace.udir]: what it makes visible is not known */
        note_unknown_scope(current_scope);
        return;
    }
    if (declaration.is(SyntaxKind::UsingEnumDeclaration)) {
        /* [enum.udecl]/2: it declares the enumerators of the enumeration it
           names, none of the names written in it (the alias template of
           using enum A<int>; stays what it is); which enumerators are not
           known when it was refused, and none when it is ill-formed */
        if (!hold_ill_formed)
            note_unknown_scope(current_scope);
        return;
    }
    if (declaration.is(SyntaxKind::UsingDeclaration,
                       SyntaxKind::NamespaceAliasDefinition)) {
        /* the names they bring into the scope: each using-declarator's
           last identifier, the alias; not the namespaces and classes
           named on the way */
        OwnedArray<SyntaxRef> work;
        work.append(declaration);
        while (!work.empty()) {
            SyntaxRef x = work.back();
            work.resize(work.size() - 1);
            if (x.is(SyntaxKind::NestedNameSpecifier,
                     SyntaxKind::QualifiedNamespaceSpecifier))
                continue;
            uint32_t i = 0;
            for (SyntaxElement c : x.elements()) {
                bool second = i++ == 1;
                if (!c.is_token())
                    work.append(c);
                else if (c.is_identifier() &&
                         (x.is(SyntaxKind::UsingDeclarator) ||
                          (x == declaration && second)))
                    ids.append(c.token());
            }
        }
    } else if (alias_declaration_of(declaration)
                   .is(SyntaxKind::AliasDeclaration)) {
        /* [dcl.typedef]/2: an alias-declaration declares the identifier
           after using; the names in its type-id are used, not declared
           (holding them would hide a using-declaration's name from every
           later lookup) */
        SyntaxRef alias = alias_declaration_of(declaration);
        if (alias.size() > 1) {
            SyntaxElement declared = first_element(alias.elements(1));
            if (declared.is_identifier())
                ids.append(declared.token());
        }
    } else if (declaration.is(SyntaxKind::ExplicitInstantiation)) {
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
        TokenIndex start = declaration.first_token();
        SyntaxElement instantiated = last_element(declaration.elements());
        if (instantiated.is(SyntaxKind::SimpleDeclaration)) {
            TokenIndex specifiers_end = 0;
            bool declarators = false;
            for (auto c : instantiated.elements()) {
                if (c.is(SyntaxKind::DeclSpecifierSeq))
                    specifiers_end = c.end_token();
                else if (c.is_node() && c.init_declarators())
                    declarators = true;
            }
            if (declarators && specifiers_end)
                start = specifiers_end;
        }
        int depth = 0;
        int angles = 0;
        for (TokenIndex t = start; t < declaration.end_token(); t++) {
            const Token &tok = tokens[t];
            if (tok.kind == TokenKind::OperatorOrPunctuator) {
                switch (preprocessing_op_or_punc_primary(tok.op_or_punc)) {
                case PreprocessingOpOrPunc::LeftParenthesis:
                case PreprocessingOpOrPunc::LeftBracket:
                case PreprocessingOpOrPunc::LeftBrace:
                    depth++;
                    break;
                case PreprocessingOpOrPunc::RightParenthesis:
                case PreprocessingOpOrPunc::RightBracket:
                case PreprocessingOpOrPunc::RightBrace:
                    depth--;
                    break;
                case PreprocessingOpOrPunc::Less:
                    if (!depth)
                        angles++;
                    break;
                case PreprocessingOpOrPunc::Greater:
                    if (!depth && angles)
                        angles--;
                    break;
                case PreprocessingOpOrPunc::GreaterGreater:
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
            if (tok.kind != TokenKind::Identifier || depth || angles)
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
        auto is_punctuator_at = [&](TokenIndex at, PreprocessingOpOrPunc op) {
            const Token &x = tokens[at];
            return x.kind == TokenKind::OperatorOrPunctuator &&
                   preprocessing_op_or_punc_primary(x.op_or_punc) == op;
        };
        auto is_scope_operator = [&](TokenIndex at) {
            const Token &x = tokens[at];
            return x.kind == TokenKind::OperatorOrPunctuator &&
                   preprocessing_op_or_punc_primary(x.op_or_punc) ==
                       PreprocessingOpOrPunc::ColonColon;
        };
        /* not a template-head's: its names are the template's parameters
           and what their types and defaults name ([temp.param]) */
        TokenIndex start = declaration.first_token();
        for (SyntaxRef x = declaration;
             x.is(SyntaxKind::TemplateDeclaration) && x.size() >= 2 &&
             first_element(x.elements()).is(SyntaxKind::TemplateHead) &&
             !last_element(x.elements()).is_token();
             x = last_element(x.elements()))
            start = first_element(x.elements()).end_token();
        /* [dcl.type.simple]/2: a declaration that begins with a name no
           lookup finds, then a declarator (T *x;), uses it as an unknown
           type-name ([impl.clang] "unknown type name"): it declares the
           declarator's name, not that one */
        TokenIndex unknown_type_name;
        TokenIndex type_specifier_end;
        /* (or a template-id of it, B<int> *x;: [impl.clang] "no template
           named 'B'") */
        TokenIndex after_name = start + 1;
        if (after_name < declaration.end_token() &&
            is_punctuator_at(after_name, PreprocessingOpOrPunc::Less)) {
            int angles = 0;
            TokenIndex k = after_name;
            for (; k < declaration.end_token(); k++) {
                if (is_punctuator_at(k, PreprocessingOpOrPunc::Less))
                    angles++;
                else if (is_punctuator_at(k, PreprocessingOpOrPunc::Greater) &&
                         !--angles)
                    break;
            }
            after_name = k + 1;
        }
        if (after_name < declaration.end_token() &&
            tokens[start].kind == TokenKind::Identifier &&
            (tokens[after_name].kind == TokenKind::Identifier ||
             is_punctuator_at(after_name, PreprocessingOpOrPunc::Star) ||
             is_punctuator_at(after_name, PreprocessingOpOrPunc::Ampersand))) {
            LookupResult found =
                lookup_unqualified(tokens.identifier(start), LookupFilter::Any);
            if (!found.entity && !found.unknown && !found.ambiguous)
                unknown_type_name = start;
            /* (one lookup finds a type or a template of: the type-specifier
               it starts, T1<C2:N1> var;, whose names and template-arguments
               are used, [dcl.type.simple]/1) */
            if (found.entity && !found.unknown && !found.ambiguous) {
                Entity::Kind kind = entity_table[found.entity].kind;
                if (kind == Entity::Kind::ClassType ||
                    kind == Entity::Kind::Enumeration ||
                    kind == Entity::Kind::TypedefName)
                    type_specifier_end = after_name;
            }
            /* (a class template's name is bound to the name its definition
               holds for it, which class_template_of resolves) */
            if (!found.entity && !found.ambiguous && found.unknown_entity &&
                entity_table[found.unknown_entity].held_by_template &&
                class_template_of(found.unknown_entity))
                type_specifier_end = after_name;
        }
        for (TokenIndex t = start; t < declaration.end_token(); t++) {
            const Token &tok = tokens[t];
            if (t == unknown_type_name)
                continue;
            if (t < type_specifier_end)
                continue;
            /* a name before or after :: is a qualifier or a member of
               another scope declared again ([dcl.meaning]/1), not a name
               this declaration brings into the scope */
            bool qualified =
                (t + 1 < declaration.end_token() && is_scope_operator(t + 1)) ||
                (t > declaration.first_token() && is_scope_operator(t - 1));
            /* ... and so is a simple-template-id's name before :: (X<T>::f,
               a member of a specialization declared again) */
            if (tok.kind == TokenKind::Identifier && !qualified &&
                t + 1 < declaration.end_token() &&
                is_punctuator_at(t + 1, PreprocessingOpOrPunc::Less)) {
                int angles = 0, nested = 0;
                for (TokenIndex k = t + 1; k < declaration.end_token(); k++) {
                    if (is_punctuator_at(
                            k, PreprocessingOpOrPunc::LeftParenthesis) ||
                        is_punctuator_at(k, PreprocessingOpOrPunc::LeftBracket))
                        nested++;
                    else if (is_punctuator_at(
                                 k, PreprocessingOpOrPunc::RightParenthesis) ||
                             is_punctuator_at(
                                 k, PreprocessingOpOrPunc::RightBracket))
                        nested--;
                    else if (!nested &&
                             is_punctuator_at(k, PreprocessingOpOrPunc::Less))
                        angles++;
                    else if (!nested && is_punctuator_at(
                                            k, PreprocessingOpOrPunc::Greater))
                        angles--;
                    if (nested < 0 ||
                        is_punctuator_at(k, PreprocessingOpOrPunc::LeftBrace) ||
                        is_punctuator_at(k, PreprocessingOpOrPunc::Semicolon))
                        break;
                    if (!nested && !angles) {
                        qualified = k + 1 < declaration.end_token() &&
                                    is_scope_operator(k + 1);
                        break;
                    }
                }
            }
            /* a typename-specifier's simple-template-id before ::
               (typename only_int<T>::type) names a type, never what the
               declaration declares; its template-arguments neither */
            if (tok.kind == TokenKind::Identifier && !depth &&
                t > declaration.first_token() &&
                syntax_parser.keyword_of(tokens[t - 1]) ==
                    StandardKeyword::Typename &&
                t + 1 < declaration.end_token() &&
                is_punctuator_at(t + 1, PreprocessingOpOrPunc::Less)) {
                TokenIndex close = 0;
                int angles = 0, nested = 0;
                for (TokenIndex k = t + 1;
                     k < declaration.end_token() && !close; k++) {
                    if (is_punctuator_at(
                            k, PreprocessingOpOrPunc::LeftParenthesis) ||
                        is_punctuator_at(k,
                                         PreprocessingOpOrPunc::LeftBracket) ||
                        is_punctuator_at(k, PreprocessingOpOrPunc::LeftBrace))
                        nested++;
                    else if (is_punctuator_at(
                                 k, PreprocessingOpOrPunc::RightParenthesis) ||
                             is_punctuator_at(
                                 k, PreprocessingOpOrPunc::RightBracket) ||
                             is_punctuator_at(
                                 k, PreprocessingOpOrPunc::RightBrace))
                        nested--;
                    else if (!nested &&
                             is_punctuator_at(k, PreprocessingOpOrPunc::Less))
                        angles++;
                    else if (!nested &&
                             is_punctuator_at(k,
                                              PreprocessingOpOrPunc::Greater) &&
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
            if (tok.kind == TokenKind::Identifier && !depth && !qualified &&
                !initializer)
                ids.append(t);
            if (tok.kind != TokenKind::OperatorOrPunctuator)
                continue;
            switch (preprocessing_op_or_punc_primary(tok.op_or_punc)) {
            case PreprocessingOpOrPunc::Equal:
                if (!depth)
                    initializer = true;
                break;
            case PreprocessingOpOrPunc::Less:
                if (initializer && !depth &&
                    tokens[t - 1].kind == TokenKind::Identifier)
                    initializer_angles++;
                break;
            case PreprocessingOpOrPunc::Greater:
                if (initializer && !depth && initializer_angles)
                    initializer_angles--;
                break;
            case PreprocessingOpOrPunc::GreaterGreater:
                if (initializer && !depth) {
                    if (initializer_angles > 2)
                        initializer_angles -= 2;
                    else
                        initializer_angles = 0;
                }
                break;
            case PreprocessingOpOrPunc::Comma:
                if (!depth && !initializer_angles)
                    initializer = false;
                break;
            case PreprocessingOpOrPunc::LeftBrace:
            case PreprocessingOpOrPunc::LeftBracket:
            case PreprocessingOpOrPunc::LeftParenthesis:
                depth++;
                break;
            case PreprocessingOpOrPunc::RightBrace:
            case PreprocessingOpOrPunc::RightBracket:
            case PreprocessingOpOrPunc::RightParenthesis:
                depth--;
                break;
            default:
                break;
            }
        }
    } else if (declaration.is(SyntaxKind::Condition)) {
        if (declaration.size() > 1)
            ids.append(declarator_id(first_element(declaration.elements(1))));
    } else if (!headed) {
        /* (a template's: its declaration's, below) */
        declarator_ids(declaration);
    }
    /* a template's declaration: its declarator-ids too, which may be in
       parentheses (template<class T> void (f)(T);) */
    bool by_template = declaration.is(SyntaxKind::TemplateDeclaration,
                                      SyntaxKind::ExplicitSpecialization);
    for (SyntaxRef inner2 = declaration;
         inner2.is(SyntaxKind::TemplateDeclaration,
                   SyntaxKind::ExplicitSpecialization);) {
        auto t = inner2;
        if (!t.size() || last_element(t.elements()).is_token())
            break;
        inner2 = last_element(t.elements());
        if ((inner2.is(SyntaxKind::SimpleDeclaration,
                       SyntaxKind::MemberDeclaration,
                       SyntaxKind::FunctionDefinition)) &&
            (parsed_completely(inner2) ||
             (template_head_declares &&
              inner2.is(SyntaxKind::FunctionDefinition))))
            declarator_ids(inner2);
    }
    hold_enum_name(declaration);
    for (TokenIndex id : ids) {
        if (!id)
            continue;
        uint32_t name = tokens.identifier(id);
        Optional<sema::Declared> found = scope_at(current_scope).bound(name);
        bool defines_namespace =
            declaration.is(SyntaxKind::NamedNamespaceDefinition,
                           SyntaxKind::UnnamedNamespaceDefinition,
                           SyntaxKind::NestedNamespaceDefinition);
        if (found && defines_namespace &&
            entity_table[found.value()].kind == Entity::Kind::NamespaceEntity &&
            entity_table[found.value()].name == name &&
            entity_table[found.value()].enclosing == current_scope) {
            /* a namespace-definition that was not analysed: the
               namespace's members are not all known; the namespace is
               still the namespace */
            note_unknown_scope(scope_at(index_of(found)));
            continue;
        }
        /* (a declaration not analysed leaves a namespace's name in its
           own scope the namespace: [basic.scope.declarative]/4, only a
           namespace-definition may redeclare it, and that is above; an
           ill-formed one too, namespace A {} int A;) */
        if (found && !entity_table.bound_by_using(current_scope, name) &&
            entity_table[found.value()].kind == Entity::Kind::NamespaceEntity &&
            entity_table[found.value()].enclosing == current_scope)
            continue;
        if (found && (entity_table.bound_by_using(current_scope, name) ||
                      entity_table[found.value()].kind ==
                          Entity::Kind::NamespaceEntity)) {
            /* the name of another scope's entity, brought here by a
               using-declaration: here it is not known from now on */
            /* (held by this declaration: a use's refusal says which, and
               follows its error when it has one) */
            sema::Declared e = new_held_name(name, current_scope);
            entity_table.bind(current_scope, name, e);
            note_held(e);
            continue;
        }
        if (found &&
            (entity_table[found.value()].kind == Entity::Kind::ClassType ||
             entity_table[found.value()].kind == Entity::Kind::Enumeration) &&
            declared_by(found.value(), declaration)) {
            /* a declarator-id never names the class or enumeration its
               declaration's specifier defines (typedef struct S {...} S
               __attribute__((aligned(8)))): the name is the declarator's
               entity's, not known; the class stays the one an
               elaborated-type-specifier would find, behind it
               ([basic.scope.hiding]/2) */
            sema::Declared e = new_held_name(name, current_scope);
            entity_table[e].held_by_template = by_template;
            note_held(e);
            entity_table.set(entity_table[e], &EntityDetails::hidden_type,
                             index_of(found));
            entity_table.bind(current_scope, name, e);
            continue;
        }
        if (found) {
            /* a declaration of the name that analysis could not follow
               (an overload, a redeclaration with default arguments ...):
               what the name denotes is not known from here on */
            /* (an ill-formed redeclaration of a function or a variable
               template leaves it what its first declaration declared) */
            if (!declared_by(found.value(), declaration) &&
                !(hold_ill_formed &&
                  (entity_table[found.value()].kind == Entity::Kind::Function ||
                   variable_template_of(found) ||
                   /* [impl.clang] an ill-formed partial specialization
                      leaves the class template as it was */
                   (class_template && class_template_of(found))))) {
                entity_table[found.value()].kind = Entity::Kind::None;
                if (by_template)
                    entity_table[found.value()].held_by_template = true;
                note_held(found.value());
                /* a function template's name declared again (an explicit
                   specialization, an overload): its calls need more than
                   the template */
                for (FunctionTemplate &t : function_templates)
                    if (t.name == index_of(found))
                        t.unusable = true;
            }
            continue;
        }
        sema::Declared e = new_held_name(name, current_scope);
        entity_table[e].held_by_template = by_template;
        note_held(e);
        entity_table.bind(current_scope, name, e);
    }
}

/* whether the node is one of the entity's declarations */
bool SemanticAnalysis::declared_by(sema::Declared e, SyntaxRef node) const
{
    for (DeclarationIndex d = entity_table[e].first_declaration; d;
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
AnalysisResult SemanticAnalysis::declarator_qualifier(SyntaxRef nested,
                                                      DeclaratorMeaning &m)
{
    /* [dcl.meaning]/1: a qualified member declaration that is no friend
       is ill-formed whatever its qualifier names (another class or its
       own), so one the analysis cannot resolve (a dependent B<T>::f) is
       judged all the same */
    bool class_member = defining_class && !friend_declarator &&
                        !function_state.active &&
                        !substituting_function_declarator && !instantiating &&
                        !tokens.files.behavior.microsoft_extensions;
    size_t unsupported_before = unsupported.size();
    auto scope_analysed = nested_name_specifier(nested);
    if (scope_analysed.result() == AnalysisResult::Unsupported &&
        class_member) {
        unsupported.resize(unsupported_before);
        return ill_formed(nested,
                          "a qualified declarator at block or class scope",
                          "dcl.meaning");
    }
    if (scope_analysed.result() != AnalysisResult::WellFormed)
        return scope_analysed.result();
    auto scope = scope_analysed.value();
    /* ([temp.fct]/1: a function template's parameters make a scope of
       their own at namespace scope, which a namespace-qualified
       declarator-id there is in: template<class T> void N::f(T) {})
       */
    bool template_head_at_namespace =
        is_namespace(declared_or_none(scope.entity)) &&
        (substituting_function_declarator || instantiating ||
         (!function_state.active && !defining_class &&
          entity_table[current_scope].template_scope &&
          is_namespace(
              declared_or_none(entity_table[current_scope].enclosing))));
    if (!template_head_at_namespace &&
        (at_block_scope() || function_state.active ||
         (defining_class && !friend_declarator))) {
        /* (clang warns of a class's own name as extra qualification, and
           a template's parameters make a scope that is_block_scope takes
           for a block's: neither is judged) */
        if (function_state.active ||
            (defining_class && scope.entity != scope_of(defining_class) &&
             !tokens.files.behavior.microsoft_extensions))
            return ill_formed(nested,
                              "a qualified declarator at block or class scope",
                              "dcl.meaning");
        /* [dcl.meaning]/1: a member declaration qualified by its own class
           is clang's "extra qualification on member", an error outside
           Microsoft mode [impl.clang] */
        if (defining_class && scope.entity == scope_of(defining_class) &&
            !function_state.active &&
            !tokens.files.behavior.microsoft_extensions) {
            if (friend_declarator)
                return ill_formed(nested,
                                  "a member declaration shall not be "
                                  "qualified by its own class",
                                  "dcl.meaning");
            /* (clang declares it as if unqualified all the same) */
            return recovered_error_at(nested.first_token(),
                                      "a member declaration shall not be "
                                      "qualified by its own class",
                                      "dcl.meaning");
        }
        /* [ext:microsoft_declspec] in Microsoft mode the qualification is
           extra (clang: -Wmicrosoft-extra-qualification): the member is
           declared as if unqualified */
        if (defining_class && scope.entity == scope_of(defining_class) &&
            !friend_declarator)
            return AnalysisResult::WellFormed;
        return not_supported_because(
            nested, "dcl.meaning",
            "a qualified declarator at block or class scope");
    }
    /* [basic.lookup.qual]/3: what follows the qualified-id is looked up in
       its namespace, not in the class a friend declaration is in
       ([impl.clang] which clang still searches after the namespace's
       scopes, friend_lookup_class) */
    if (is_namespace(declared_or_none(scope.entity)) && friend_declarator &&
        defining_class)
        friend_lookup_class = scope_of(defining_class);
    /* C++03 [class.friend]/2 named "functions ... of other classes": a
       friend member function of the class being defined is ill-formed
       before C++11, which allows it (CWG372; [impl.clang] "friends cannot
       be members of the declaring class" in C++98 only) */
    if (friend_declarator && defining_class &&
        scope.entity == scope_of(defining_class) &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus11)
        return ill_formed(nested,
                          "a friend function of a class is no member of "
                          "that class before C++11",
                          "class.friend");
    /* (from C++11 it is the member the class declared before it) */
    bool own_member_friend = friend_declarator && defining_class &&
                             scope.entity == scope_of(defining_class);
    /* (a class around the one being defined names the members it declared
       before the nested class) */
    if (friend_declarator && defining_class)
        for (sema::Scope k = scope_of(defining_class).parent(); !k.is_global();
             k = k.parent())
            own_member_friend = own_member_friend || k.index() == scope.entity;
    defining_class = {};
    if (is_namespace(declared_or_none(scope.entity))) {
        m.qualified_namespace = true;
        m.namespace_qualifier = scope.entity;
        return AnalysisResult::WellFormed;
    }
    require_complete(declared_or_none(scope.entity));
    const Entity &c = entity_table[scope.entity];
    if (c.kind != Entity::Kind::ClassType ||
        (!entity_table[scope.entity].details().size && !own_member_friend))
        return ill_formed(nested,
                          "a declarator's nested-name-specifier shall name a "
                          "namespace or a complete class",
                          "basic.lookup.qual");
    m.qualifier = scope.entity;
    return AnalysisResult::WellFormed;
}

namespace
{

/* an alignment-specifier, or an attribute-specifier-seq of them alone */
bool alignments_only(SyntaxElement n)
{
    if (n.is(SyntaxKind::AlignmentSpecifier))
        return true;
    if (!n.is(SyntaxKind::AttributeSpecifierSeq))
        return false;
    for (auto child : n.elements())
        if (!child.is(SyntaxKind::AlignmentSpecifier))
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
AnalysisResult SemanticAnalysis::declarator(SyntaxRef declaration,
                                            SyntaxElement d,
                                            QualifiedType &type,
                                            DeclaratorMeaning &m)
{
    using Punct = PreprocessingOpOrPunc;
    if (d.is_token()) {
        if (d.is(Punct::Ellipsis)) {
            /* [dcl.decl]/1: noptr-abstract-pack-declarator is "...";
               [dcl.fct]/21: only in a parameter-declaration, which then
               declares a pack ([temp.param]/17 for a non-type template
               parameter) */
            if (!pack_declarator || m.pack)
                return not_supported_because(
                    declaration, "temp.variadic",
                    "an ellipsis in a declarator that takes no pack");
            m.pack = d.token();
            return AnalysisResult::WellFormed;
        }
        if (!d.is_identifier())
            return not_supported_because(
                declaration, "dcl.decl",
                "a declarator-id that is no identifier");
        m.has_id = true;
        m.id = d.token();
        return AnalysisResult::WellFormed;
    }
    SyntaxRef n = d;
    switch (d.kind()) {
    case SyntaxKind::PtrDeclarator:
    case SyntaxKind::PtrAbstractDeclarator: {
        /* ptr-operator ptr-declarator */
        if (!first_element(d.elements()).ptr_operator())
            return not_supported_because(
                n, "dcl.decl", "a pointer declarator with no pointer operator");
        AnalysisResult r =
            pointer_operator(first_element(d.elements()), type, m);
        if (r != AnalysisResult::WellFormed || d.size() == 1)
            return r;
        if (d.size() != 2)
            return not_supported_because(
                n, "dcl.decl", "a pointer declarator with extra parts");
        return declarator(declaration, last_element(d.elements()), type, m);
    }
    case SyntaxKind::ParametersAndQualifiers: {
        /* an abstract declarator that is only its parameters */
        AnalysisResult r = function(n, type);
        m.exceptions = function_exceptions;
        return r;
    }
    case SyntaxKind::NoptrDeclarator:
    case SyntaxKind::NoptrAbstractDeclarator:
        break;
    case SyntaxKind::QualifiedId: {
        /* [dcl.meaning]/1: a member of a class declared again, the
           declarator-id alone (a static data member's definition,
           [class.static.data]): class-name :: identifier */
        auto q = d.qualified_id();
        if (declarator_template_id && q.size() == 2 &&
            q.nested_name_specifier() &&
            last_element(q.elements()).is(SyntaxKind::SimpleTemplateId) &&
            first_element(last_element(q.elements()).elements())
                .is_identifier()) {
            /* [temp.expl.spec]/1: a variable template's specialization
               named by a qualified template-id */
            VTRY(r, declarator_qualifier(q.nested_name_specifier(), m));
            declarator_template_id = false;
            m.template_id = last_element(q.elements());
            m.has_id = true;
            m.id = first_element(last_element(q.elements()).elements()).token();
            return AnalysisResult::WellFormed;
        }
        if (q.size() != 2 || !q.nested_name_specifier() || !q.identifier()) {
            /* (a qualifier this declaration may not have, at class scope:
               ill-formed whatever the name is) */
            if (q.nested_name_specifier() && defining_class &&
                declarator_qualifier(q.nested_name_specifier(), m) ==
                    AnalysisResult::IllFormed)
                return AnalysisResult::IllFormed;
            return not_supported_because(
                n, "dcl.meaning",
                "a qualified declarator-id that is no plain name");
        }
        VTRY(r, declarator_qualifier(q.nested_name_specifier(), m));
        m.has_id = true;
        m.id = q.identifier().token();
        return AnalysisResult::WellFormed;
    }
    case SyntaxKind::AbstractDeclarator:
    case SyntaxKind::Declarator:
        return trailing_return(declaration, n, type, m);
    case SyntaxKind::GnuDeclarator: {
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
            OwnedBuffer written;
            tokens.spelling(literal.token(), written.get());
            if (written.size() < 2 ||
                memchr(written.data(), '\\', written.size()))
                return not_supported_because(
                    n, "ext.gnu", "an asm label with an escape sequence");
            m.asm_label = literal.token();
        }
        return declarator(declaration, first_element(d.elements()), type, m);
    }
    case SyntaxKind::OperatorFunctionId:
        return operator_function_id(n, m);
    case SyntaxKind::LiteralOperatorId:
        return literal_operator_id(n, m);
    case SyntaxKind::ConversionFunctionId:
        /* [class.conv.fct]/1: the type is the declaration's
           (conversion_function_member) */
        m.has_id = true;
        m.id = first_element(d.elements()).token();
        m.conversion_function = true;
        tokens.name_token(m.id, conversion_function_name());
        return AnalysisResult::WellFormed;
    case SyntaxKind::SimpleTemplateId:
        /* [temp.expl.spec]/1: a specialization's template-id, the whole
           declarator (a variable template's) */
        /* [temp.expl.spec]/1: a variable's template-id declarator
           outside template<> ([impl.clang] "template specialization
           requires 'template<>'"; a function's below) */
        if (!declarator_template_id &&
            first_element(d.elements()).is_identifier() &&
            current_declaration &&
            current_declaration.is(SyntaxKind::SimpleDeclaration) &&
            current_scope.namespace_scope()) {
            if (analysing)
                analysing->specialization_without_head = true;
            return ill_formed(n,
                              "an explicit specialization is introduced by "
                              "template<>",
                              "temp.expl.spec");
        }
        if (!declarator_template_id ||
            !first_element(d.elements()).is_identifier())
            return not_supported_because(
                n, syntax_kind_subclause(n.kind()),
                "a template-id declarator that is no specialization's");
        declarator_template_id = false;
        m.template_id = n;
        m.has_id = true;
        m.id = first_element(d.elements()).token();
        return AnalysisResult::WellFormed;
    default:
        return not_supported_because(n, syntax_kind_subclause(n.kind()),
                                     "a declarator of this kind");
    }
    /* the head: ( ptr-declarator ) or the declarator-id, or none in an
       abstract declarator; then the suffixes */
    sema::Scope scope_before = current_scope;
    /* the scope a qualified declarator-id changes is back however this
       function returns */
    ScopedValue in_qualifier(current_scope);
    uint32_t i = 0;
    bool has_head = false;
    SyntaxElement head = {};
    auto parts = NoptrDeclaratorParts(n);
    auto id = parts.declarator_id();
    /* [dcl.meaning]/6: a parenthesized qualified declarator-id, int
       (S::f)(int) const, is S::f's: its suffixes are the member's, looked
       up in its class ([basic.lookup.qual]/3); (~S)() is ~S() */
    auto qualified = id;
    bool parenthesized_qualified = false;
    if (first_element(d.elements()).is(Punct::LeftParenthesis))
        if (auto inner = parts.parenthesized();
            inner && (inner.qualified_id() || inner.destructor_type_id())) {
            qualified = inner;
            parenthesized_qualified = true;
        }
    if (first_element(d.elements()).is(Punct::LeftParenthesis) &&
        !parenthesized_qualified) {
        auto inner = parts.parenthesized();
        if (!inner)
            return not_supported_because(
                n, "dcl.decl",
                "empty or unexpected parentheses in a declarator");
        has_head = true;
        head = inner;
        i = 3;
        /* [ext:gnu_attributes] ( gnu-attribute-specifier-seq ptr-declarator ):
           the attributes are the declarator's, as after it */
        for (uint32_t k = 0; k < parts.parenthesized_attributes(); k++) {
            VTRY(r,
                 gnu_attribute_specifier(parts.parenthesized_attribute(k), m));
            i++;
        }
        /* the suffixes are of the type the parenthesized declarator
           derives from (a pointer's or a pointer to member's function
           type, [dcl.mptr]/1), whose cv-qualifier-seq is not a member
           function's ([dcl.fct]/6); a bare parenthesized declarator-id
           like `T (min)() const` or `(operator int)() const` keeps the member's cv-qualifier-seq
           ([dcl.meaning]/6). */
        /* (a function declarator of the member inside the parentheses,
           (g() throw(U)): its own suffixes are the member's) */
        bool member_inside = false;
        if (inner.is(SyntaxKind::NoptrDeclarator) && inner.size() >= 2) {
            TokenIndex from = inner.first_token();
            while (is_operator(tokens[from],
                               PreprocessingOpOrPunc::LeftParenthesis))
                from++;
            member_inside = tokens[from].kind == TokenKind::Identifier;
        }
        if (!inner.is_identifier() && !member_inside &&
            !inner.is(SyntaxKind::OperatorFunctionId,
                      SyntaxKind::ConversionFunctionId,
                      SyntaxKind::LiteralOperatorId, SyntaxKind::QualifiedId))
            in_member_declarator = false;
    } else if (parts.ellipsis()) {
        /* [dcl.fct]/21: "A declarator-id or abstract-declarator
           containing an ellipsis shall only be used in a
           parameter-declaration.  When it is part of a
           parameter-declaration-clause, the parameter-declaration declares
           a function parameter pack" */
        if (!pack_declarator)
            return ill_formed(n,
                              "a declarator-id or abstract-declarator "
                              "containing an ellipsis shall only be used in a "
                              "parameter-declaration",
                              "dcl.fct");
        if (m.pack)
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
    } else if (!declarator_template_id &&
               id.simple_template_id().template_name() && current_declaration &&
               current_declaration.is(SyntaxKind::SimpleDeclaration) &&
               current_scope.namespace_scope()) {
        /* [temp.expl.spec]/1: a function's template-id declarator outside
           template<>, as a variable's above) */
        if (analysing)
            analysing->specialization_without_head = true;
        return ill_formed(n,
                          "an explicit specialization is introduced by "
                          "template<>",
                          "temp.expl.spec");
    } else if (declarator_template_id &&
               id.simple_template_id().template_name()) {
        /* [temp.expl.spec]/1, [temp.explicit]/3: a specialization's
           template-id (its template-name the declarator-id's name) */
        m.template_id = id;
        declarator_template_id = false;
        has_head = true;
        head = first_element(id.elements());
        i = 1;
    } else if (declarator_template_id && id.is(SyntaxKind::TemplateId) &&
               id.size() >= 3 &&
               first_element(id.elements()).operator_function_id()) {
        /* [temp.names]/1, [temp.explicit]/3: a specialization of an
           operator function template, operator-function-id < arguments >
           (an operator-function-id is a template-name) */
        VTRY(r, operator_function_id(
                    first_element(id.elements()).operator_function_id(), m));
        m.template_id = id;
        declarator_template_id = false;
        has_head = true;
        head = first_element(id.elements());
        i = 1;
    } else if (id.operator_function_id() || id.literal_operator_id() ||
               id.conversion_function_id()) {
        /* [over.oper]/1, [over.literal]/1: an operator function's name */
        has_head = true;
        head = id;
        i = 1;
    } else if (auto q = qualified.qualified_id()) {
        /* [dcl.meaning]/1: "When the declarator-id is qualified, the
           declaration shall refer to a previously declared member of the
           class or namespace to which the qualifier refers": a
           nested-name-specifier that is one class-name of the global
           namespace */
        SyntaxElement name;
        if (q.size() == 2)
            name = last_element(q.elements());
        SyntaxElement destructor_id;
        if (auto dtor = name.destructor_type_id();
            q.size() == 2 && dtor.size() == 2 && dtor.identifier()) {
            /* [class.dtor]/1: ~ class-name */
            m.destructor = true;
            name = dtor.identifier();
        } else if (q.size() == 2 && dtor.size() == 2 &&
                   last_element(dtor.elements())
                       .is(SyntaxKind::SimpleTemplateId)) {
            /* ... a class-name that is a simple-template-id (~A<T>) */
            m.destructor = true;
            destructor_id = last_element(dtor.elements());
            name =
                SyntaxRef(destructor_id).simple_template_id().template_name();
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
        bool operator_template =
            !m.destructor && declarator_template_id &&
            name.is(SyntaxKind::TemplateId) && name.size() >= 3 &&
            first_element(name.elements()).operator_function_id();
        if (q.size() != 2 || !q.nested_name_specifier() ||
            (!operator_name && !template_name && !operator_template &&
             !name.is_identifier()))
            return not_supported_because(
                q, "dcl.meaning",
                "a qualified declarator naming this kind of entity");
        VTRY(r, declarator_qualifier(q.nested_name_specifier(), m));
        if (m.destructor && m.qualifier.is_global())
            return not_supported_because(
                q, "class.dtor", "a destructor qualified by a namespace");
        if (destructor_id) {
            /* (looked up in the class, [basic.lookup.qual]/3) */
            ScopedValue<sema::Scope> in_class(current_scope, m.qualifier);
            VTRY_SET(r, destructor_template_id(destructor_id,
                                               m.qualifier.to_class()));
        }
        has_head = true;
        if (template_name || operator_template) {
            m.template_id = name;
            declarator_template_id = false;
            head = first_element(name.elements());
        } else {
            head = name;
        }
        i = 1;
        if (parenthesized_qualified)
            i = 3;
        /* the suffixes are the member's: a cv-qualifier-seq may follow one
           of a class */
        in_member_declarator = !m.qualifier.is_global();
        /* [basic.lookup.qual]/3: "In a declaration in which the declarator-id
           is a qualified-id, names used before the qualified-id being declared
           are looked up in the defining namespace scope; names following the
           qualified-id are looked up in the scope of the member's class or
           namespace.": the parameters are analysed in that scope (of a
           member template defined outside its class, [temp.mem]/1: the
           member's template-parameters' scope, whose enclosing scope is
           the class's, [temp.local]) */
        if (!m.qualifier.is_global() &&
            entity_table[scope_before].enclosing == m.qualifier)
            current_scope = scope_before;
        else if (!m.qualifier.is_global() &&
                 entity_table[scope_before].template_scope &&
                 entity_table[m.qualifier].instantiation) {
            /* (a member template's definition instantiated for a
               specialization of its class: its template-parameters'
               scope inside that specialization, [temp.local]) */
            entity_table[scope_before].enclosing = m.qualifier;
            current_scope = scope_before;
        } else if (!m.qualifier.is_global())
            current_scope = m.qualifier;
        else if (entity_table[scope_before].kind == Entity::Kind::BlockScope &&
                 entity_table[scope_before].enclosing == m.namespace_qualifier)
            /* (a friend template's: its template-parameters' scope) */
            current_scope = scope_before;
        else if (entity_table[scope_before].template_scope &&
                 is_namespace(
                     declared_or_none(entity_table[scope_before].enclosing))) {
            /* [basic.lookup.qual]/3: what follows a function template's
               namespace-qualified declarator-id is looked up in that
               namespace, behind the template-parameters: their scope
               is the namespace's inner one */
            entity_table[scope_before].enclosing = m.namespace_qualifier;
            current_scope = scope_before;
        } else
            current_scope = m.namespace_qualifier;
    } else if (auto u = qualified.destructor_type_id()) {
        /* [class.dtor]/1: ~ class-name, in its class */
        SyntaxElement class_id;
        if (u.size() == 2 &&
            last_element(u.elements()).is(SyntaxKind::SimpleTemplateId))
            class_id = last_element(u.elements());
        /* [class.dtor]/1: a destructor is a member: an unqualified ~X
           outside a class is no declaration of one */
        if (!in_member_declarator && !friend_allowed)
            return ill_formed(qualified,
                              "a destructor must be a member function",
                              "class.dtor");
        if (!in_member_declarator || u.size() != 2 ||
            (!u.identifier() && !class_id))
            return not_supported_because(
                qualified, "dcl.meaning",
                "a destructor name outside its member declaration");
        m.destructor = true;
        has_head = true;
        head = u.identifier();
        if (class_id) {
            /* (the class whose member-declaration this is: a special
               member's, else the class being defined, = default's) */
            Optional<sema::Scope> owner = special_member_class;
            if (!owner)
                owner = scope_of(defining_class);
            VTRY(r, destructor_template_id(class_id, owner->to_class()));
            head = SyntaxRef(class_id).simple_template_id().template_name();
        }
        i = 1;
        if (parenthesized_qualified)
            i = 3;
    }
    struct Suffix {
        bool function;
        uint32_t child;
        bool has_bound;
    };
    OwnedArray<Suffix> suffixes;
    OwnedArray<SyntaxElement> written;
    for (SyntaxElement part : d.elements()) {
        /* [ext:gnu_attributes] several __attribute__((...)) in a row: each
           one's rules */
        if (part.is(SyntaxKind::AttributeSpecifierSeq) &&
            first_element(part.elements())
                .is(SyntaxKind::GnuAttributeSpecifier)) {
            for (SyntaxElement one : part.elements())
                written.append(one);
            continue;
        }
        written.append(part);
    }
    while (i < written.size()) {
        auto c = written[i];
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
                OwnedArray<SyntaxElement> work;
                work.append(c);
                while (!work.empty()) {
                    SyntaxElement e = work.back();
                    work.resize(work.size() - 1);
                    if (e.is(SyntaxKind::AlignmentSpecifier)) {
                        uint64_t a = 0;
                        VTRY(ar,
                             alignment_specifier(e.alignment_specifier(), a));
                        common::keep_max(m.aligned, a);
                        m.alignas_suffix = true;
                        m.alignas_suffix_value =
                            std::max(a, m.alignas_suffix_value);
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
                if (TokenIndex t = statement_only_attribute(c.first_token(),
                                                            c.end_token()))
                    return ill_formed_at_token(
                        t, "this attribute cannot be applied to a declaration",
                        "dcl.attr");
                if (attributes_as_gnu(c, flags)) {
                    for (TokenIndex t = c.first_token(); t < c.end_token(); t++)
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
        } else if (c.is(Punct::LeftBracket)) {
            bool has_bound = i + 1 < written.size() &&
                             !written[i + 1].is(Punct::RightBracket);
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
    const uint32_t noescape_before = noescape_parameters;
    for (size_t k = suffixes.size(); k-- > 0;) {
        const Suffix &x = suffixes[k];
        AnalysisResult r{};
        if (x.function) {
            ScopedValue<bool> parameters(variable_length_declarator, false);
            ScopedValue<bool> parameter_bounds(constant_bound_declarator,
                                               false);
            r = function(written[x.child], type);
            m.exceptions = function_exceptions;
        } else if (x.has_bound)
            r = array(n, written[x.child], type);
        else
            r = array(n, {}, type);
        if (r != AnalysisResult::WellFormed)
            return r;
        /* a reference the suffix's operand was is no longer the
           declarator's outermost type */
        m.reference_made = false;
    }
    /* (a class instantiated on the way may have some of its own) */
    if (noescape_parameters != noescape_before &&
        names_noescape(n.first_token(), n.end_token()) &&
        (!has_head ||
         head.is(SyntaxKind::PtrDeclarator, SyntaxKind::NoptrDeclarator) ||
         names_keyword(declaration.first_token(), n.first_token(),
                       StandardKeyword::Typedef)))
        return not_supported_because(
            n, "dcl.fct", "a function type with a noescape parameter");
    /* (a parenthesized declarator without suffixes of its own leaves the
       member's exception specification to the function declarator inside
       the parentheses: (g() throw(U))) */
    if (!suffixes.empty() || !has_head || !head.is(SyntaxKind::NoptrDeclarator))
        in_member_declarator = false;
    current_scope = scope_before;
    if (!has_head)
        return AnalysisResult::WellFormed;
    AnalysisResult r = declarator(declaration, head, type, m);
    if (r == AnalysisResult::WellFormed)
        implicitly_non_throwing(m, type);
    return r;
}

/* [class.dtor]/1: the class-name after ~ of a destructor's declarator-id,
   a simple-template-id, "names the same class as the nested-name-specifier"
   or, in its member-declaration, the class */
AnalysisResult SemanticAnalysis::destructor_template_id(SyntaxRef id,
                                                        sema::Class c)
{
    TypeIndex named;
    VTRY(r, template_type(id, {}, false, named));
    if (type_table[named].kind != Type::Kind::ClassType ||
        type_table[named].entity != c)
        return ill_formed(id,
                          "expected the class name after '~' to name the "
                          "enclosing class",
                          "class.dtor");
    return AnalysisResult::WellFormed;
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
void SemanticAnalysis::implicitly_non_throwing(DeclaratorMeaning &m,
                                               QualifiedType &type)
{
    const struct Type &f = type_table[type.unqualified()];
    bool deallocation = m.allocation == AllocationFunction::Delete ||
                        m.allocation == AllocationFunction::DeleteArray;
    /* [impl.clang] __va_start is the compiler's own, the global one:
       non-throwing */
    bool builtin =
        tokens.files.behavior.microsoft_compatibility &&
        current_scope == global_scope() && m.has_id &&
        tokens[m.id].kind == TokenKind::Identifier &&
        tokens.identifier(m.id) == tokens.pp.identifier("__va_start", 10) + 1;
    if (f.kind == Type::Kind::Function &&
        m.exceptions.allows == ExceptionSpecification::Allowance::Implicit &&
        (deallocation || m.destructor || builtin ||
         m.gnu_flags.has(GnuFlag::Nothrow)))
        m.exceptions.allows = ExceptionSpecification::Allowance::None;
    if (f.kind == Type::Kind::Function && !f.non_throwing &&
        !m.exceptions.written && (deallocation || m.destructor || builtin) &&
        tokens.files.behavior.has(
            LanguageFeature::ExceptionSpecificationInType)) {
        OwnedArray<QualifiedType> parameters;
        CheckedSpan<const QualifiedType> list =
            type_table.parameters(type.unqualified());
        for (uint32_t i = 0; i < f.parameter_count; i++)
            parameters.append(list[i]);
        type = QualifiedType::make(
            type_table.function(
                f.operand, {parameters.data(), parameters.size()}, f.variadic,
                true, f.function_cv, f.function_ref),
            type.cv());
    }
}

} // namespace cplusplus
