/*
 * syntax.h: the parse as sema's rules read it (doc/PLAN-sema.md).
 *
 * The grammar views of syntax-views.h under the name `syntax::`, so that a
 * rule says syntax::Statement for what was written and Statement for what
 * it means.  Where the views do not yet tell an alternative's parts apart,
 * a reader below names the production it reads; each moves into the views
 * (syntax.h's SyntaxExtra) as they grow.
 */
#pragma once

#include <concepts>

namespace cplusplus::sema::syntax
{

/* the syntax views sema names as syntax::X (aliases: GCC 14 takes a using-declaration that another unit of the
   module has for no class) */
using AliasDeclaration = cplusplus::AliasDeclaration;
using Assignment = cplusplus::Assignment;
using BracedInitList = cplusplus::BracedInitList;
using BraceOrEqualInitializer = cplusplus::BraceOrEqualInitializer;
using ClangTypeTraitExpression = cplusplus::ClangTypeTraitExpression;
using ClassHead = cplusplus::ClassHead;
using ClassSpecifier = cplusplus::ClassSpecifier;
using CompoundStatement = cplusplus::CompoundStatement;
using CvQualifierSeq = cplusplus::CvQualifierSeq;
using Declaration = cplusplus::Declaration;
using DeclarationSeq = cplusplus::DeclarationSeq;
using Declarator = cplusplus::Declarator;
using DeclSpecifierSeq = cplusplus::DeclSpecifierSeq;
using DefiningTypeId = cplusplus::DefiningTypeId;
using ElaboratedClassSpecifier = cplusplus::ElaboratedClassSpecifier;
using ExceptionDeclaration = cplusplus::ExceptionDeclaration;
using Expression = cplusplus::Expression;
using FunctionBody = cplusplus::FunctionBody;
using FunctionDefinition = cplusplus::FunctionDefinition;
using Handler = cplusplus::Handler;
using InitializerList = cplusplus::InitializerList;
using Jump = cplusplus::Jump;
using MemberSimpleDeclaration = cplusplus::MemberSimpleDeclaration;
using MemberSpecification = cplusplus::MemberSpecification;
using NamedNamespaceDefinition = cplusplus::NamedNamespaceDefinition;
using NamespaceBody = cplusplus::NamespaceBody;
using NestedNamespaceDefinition = cplusplus::NestedNamespaceDefinition;
using NestedNameSpecifier = cplusplus::NestedNameSpecifier;
using NoexceptExpression = cplusplus::NoexceptExpression;
using NoexceptSpecifier = cplusplus::NoexceptSpecifier;
using NoptrAbstractDeclarator = cplusplus::NoptrAbstractDeclarator;
using ParameterDeclaration = cplusplus::ParameterDeclaration;
using ParametersAndQualifiers = cplusplus::ParametersAndQualifiers;
using ParenthesizedInitializer = cplusplus::ParenthesizedInitializer;
using ParenthesizedOrThis = cplusplus::ParenthesizedOrThis;
using PointerAbstractDeclarator = cplusplus::PointerAbstractDeclarator;
using PtrAbstractDeclarator = cplusplus::PtrAbstractDeclarator;
using PtrOperator = cplusplus::PtrOperator;
using QualifiedId = cplusplus::QualifiedId;
using SimpleDeclaration = cplusplus::SimpleDeclaration;
using SimpleTypeName = cplusplus::SimpleTypeName;
using Statement = cplusplus::Statement;
using StaticAssertDeclaration = cplusplus::StaticAssertDeclaration;
using TemplateDeclaration = cplusplus::TemplateDeclaration;
using TemplateHead = cplusplus::TemplateHead;
using TemplateParameter = cplusplus::TemplateParameter;
using TranslationUnit = cplusplus::TranslationUnit;
using TypeParameter = cplusplus::TypeParameter;

/*
 * [stmt.jump]/1:
 *
 *     jump-statement:
 *         break ;
 *         continue ;
 *         return expr-or-braced-init-list_opt ;
 *         coroutine-return-statement
 *         goto identifier ;
 *
 * the keyword
 */
/*
 * [dcl.fct.def.general]/1:
 *
 *     function-definition:
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator virt-specifier-seq_opt function-body
 *
 * its declarator, with or without a decl-specifier-seq before it (a
 * constructor's has none, [class.ctor]/1)
 */
inline SyntaxElement function_declarator(FunctionDefinition written)
{
    if (written.decl_specifier_seq())
        return written.declarator();
    for (SyntaxElement e : SyntaxRef(written).elements())
        if (e.is_token() || !AttributeSpecifierSeq::accepts(e.kind()))
            return e;
    return {};
}

/* [dcl.fct.def.general]/1: a function-definition's virt-specifier-seq: a
   node, or its one virt-specifier as a token (after the declarator) */
inline SyntaxElement function_virt_specifiers(FunctionDefinition written)
{
    SyntaxElement declarator = function_declarator(written);
    bool after = false;
    for (SyntaxElement e : SyntaxRef(written).elements()) {
        if (!e.is_token() && VirtSpecifierSeq::accepts(e.kind()))
            return e;
        if (after && e.is_identifier())
            return e;
        if (e == declarator)
            after = true;
    }
    return {};
}

/* [class.mem]/1: a virt-specifier-seq's virt-specifiers (a node, or its
   one virt-specifier as a token); [class.mem]/14: "A virt-specifier-seq
   shall contain at most one of each virt-specifier" (three kept) */
struct VirtSpecifierWords {
    std::array<SyntaxElement, 3> words{};
    uint32_t count = 0;
};
inline VirtSpecifierWords virt_specifier_words(SyntaxElement seq)
{
    VirtSpecifierWords out;
    if (seq.is_token()) {
        out.words[out.count++] = seq;
        return out;
    }
    for (SyntaxElement word : seq.elements())
        if (out.count < out.words.size())
            out.words[out.count++] = word;
    return out;
}

/* [class.pre]/1: a class-head's class-virt-specifier, the identifier
   after its class-head-name's */
inline SyntaxElement class_virt_specifier(ClassHead head)
{
    /* (a class-head-name of its own node is no identifier: `P<T*>`,
       `A::B`) */
    uint32_t identifiers = 0;
    if (head.class_head_name())
        identifiers = 1;
    for (SyntaxElement word : SyntaxRef(head).elements()) {
        if (!word.is_identifier())
            continue;
        identifiers++;
        if (identifiers > 1)
            return word;
    }
    return {};
}

inline StandardKeyword jump_keyword(Jump jump)
{
    return jump[0].keyword();
}
/* [stmt.select]/1:
 *     selection-statement:
 *         if constexpr_opt ( init-statement_opt condition ) statement
 *         if constexpr_opt ( init-statement_opt condition ) statement else statement
 *         switch ( init-statement_opt condition ) statement
 * its parts ({} for those it has not; C++23's `if !_opt consteval`
 * has no condition) */
struct SelectionParts {
    bool is_switch = false;
    /* constexpr, or ! and consteval: the first of them */
    SyntaxElement qualifier;
    SyntaxElement init, condition, then, otherwise;
};
inline SelectionParts selection_parts(SelectionStatement s)
{
    SelectionParts parts;
    parts.is_switch = s[0].is(StandardKeyword::Switch);
    uint32_t at = 1;
    if (!s[at].is(PreprocessingOpOrPunc::LeftParenthesis)) {
        parts.qualifier = s[at];
        while (at < s.size() &&
               !s[at].is(PreprocessingOpOrPunc::LeftParenthesis) &&
               s[at].is_token())
            at++;
    }
    if (at < s.size() && s[at].is(PreprocessingOpOrPunc::LeftParenthesis)) {
        at++;
        if (!s[at + 1].is(PreprocessingOpOrPunc::RightParenthesis))
            parts.init = s[at++];
        parts.condition = s[at++];
        at++;
    }
    parts.then = s[at++];
    if (at + 1 < s.size() && s[at].is(StandardKeyword::Else))
        parts.otherwise = s[at + 1];
    return parts;
}
/* [stmt.iter]/1:
 *     iteration-statement:
 *         while ( condition ) statement
 *         do statement while ( expression ) ;
 *         for ( init-statement condition_opt ; expression_opt ) statement
 *         for ( init-statement_opt for-range-declaration : for-range-initializer ) statement
 * its parts ({} for those it has not; a range-based for's: `range`, the
 * for-range-declaration and the for-range-initializer;
 * and `body`) */
struct IterationParts {
    StandardKeyword keyword = StandardKeyword::While;
    bool range = false;
    SyntaxElement init, condition, increment, body;
    SyntaxElement range_declaration, range_initializer;
    /* [ext:clang_for_co_await]: its co_await */
    SyntaxElement awaits;
};
inline IterationParts iteration_parts(IterationStatement s)
{
    IterationParts parts;
    parts.keyword = s[0].keyword();
    uint32_t n = s.size();
    if (parts.keyword == StandardKeyword::Do) {
        parts.body = s[1];
        parts.condition = s[4];
        return parts;
    }
    parts.body = s[n - 1];
    if (parts.keyword == StandardKeyword::While) {
        parts.condition = s[2];
        return parts;
    }
    uint32_t opening = 1;
    if (s[1].is(StandardKeyword::CoAwait)) {
        parts.awaits = s[1];
        opening = 2;
    }
    for (uint32_t i = opening + 2; i < n; i++)
        if (s[i].is(PreprocessingOpOrPunc::Colon)) {
            parts.range = true;
            parts.range_declaration = s[i - 1];
            parts.range_initializer = s[i + 1];
            if (i > opening + 2)
                parts.init = s[opening + 1];
            return parts;
        }
    parts.init = s[2];
    uint32_t at = 3;
    if (!s[at].is(PreprocessingOpOrPunc::Semicolon))
        parts.condition = s[at++];
    at++;
    if (!s[at].is(PreprocessingOpOrPunc::RightParenthesis))
        parts.increment = s[at];
    return parts;
}
/* [stmt.label]/1: which label a labeled-statement has: `case`,
   `default`, or an identifier (Goto stands for it), after its
   attribute-specifier-seq; a GNU case range `case low ... high :` */
struct LabelKind {
    StandardKeyword keyword = StandardKeyword::Goto;
    bool range = false;
    /* a case label's constant-expression, and a GNU case range's second */
    SyntaxElement value, last;
    /* its attribute-specifier-seq */
    SyntaxElement attributes;
    /* a label's identifier */
    SyntaxElement identifier;
};
inline LabelKind label_kind(LabeledStatement s)
{
    LabelKind kind;
    kind.attributes = s.attribute_specifier_seq();
    kind.identifier = s.identifier();
    for (uint32_t i = 0; i < s.size(); i++) {
        if (s[i].is(StandardKeyword::Case, StandardKeyword::Default) &&
            kind.keyword == StandardKeyword::Goto) {
            kind.keyword = s[i].keyword();
            if (kind.keyword == StandardKeyword::Case)
                kind.value = s[i + 1];
        }
        if (s[i].is(PreprocessingOpOrPunc::Ellipsis)) {
            kind.range = true;
            kind.last = s[i + 1];
        }
    }
    return kind;
}
/*
 * [dcl.attr.grammar]/1:
 *
 *     attribute-specifier:
 *         [ [ attribute-using-prefix_opt attribute-list ] ]
 *         alignment-specifier
 *     attribute:
 *         attribute-token attribute-argument-clause_opt
 *
 * and GNU's __attribute__ (( ... )) ([ext:gnu_attributes]): one
 * attribute, its attribute-token (the attribute-namespace of an
 * attribute-scoped-token or of the attribute-using-prefix, {} without one,
 * and its identifier or keyword), its arguments ({} without them: the
 * attribute-argument-clause, or a GNU attribute with its parenthesized
 * arguments) and whether it is GNU's __attribute__; `other`: an
 * alignment-specifier, as it is
 */
struct SyntaxAttribute {
    SyntaxElement scope, name, arguments, other;
    bool gnu = false;
    /* [ext:microsoft_declspec]: written in __declspec ( ... ) */
    bool declspec = false;
};

/* (one attribute-specifier's attributes as the parser keeps them: an
   attribute node, or its tokens in the specifier or in a list, `gnu ::
   name` among them) */
struct AttributeTokens {
    SyntaxElement prefix;
    SyntaxAttribute current;
    bool open = false;
};
template <class Visit> void attribute_finish(AttributeTokens &s, Visit &visit)
{
    if (s.open)
        visit(s.current);
    s.open = false;
}
template <class Visit>
void attribute_elements(SyntaxRef node, bool gnu, AttributeTokens &s,
                        Visit &visit)
{
    for (SyntaxElement e : node.elements()) {
        if (e.is_token()) {
            switch (e.punctuator()) {
            case PreprocessingOpOrPunc::Comma:
                attribute_finish(s, visit);
                continue;
            /* attribute-namespace :: : the name before is the scope */
            case PreprocessingOpOrPunc::ColonColon:
                s.current.scope = s.current.name;
                s.current.name = {};
                continue;
            /* the specifier's [ [ ] ], __attribute__ ( ( ) ) */
            case PreprocessingOpOrPunc::LeftBracket:
            case PreprocessingOpOrPunc::RightBracket:
            case PreprocessingOpOrPunc::LeftParenthesis:
            case PreprocessingOpOrPunc::RightParenthesis:
                continue;
            default:
                break;
            }
            ExtensionKeyword keyword = e.extension_keyword();
            if (keyword == ExtensionKeyword::Attribute ||
                keyword == ExtensionKeyword::Declspec)
                continue;
            if (s.open && !s.current.name) {
                s.current.name = e;
                continue;
            }
            attribute_finish(s, visit);
            s.current = {.scope = s.prefix, .name = e, .gnu = gnu};
            s.open = true;
            continue;
        }
        if (e.is(SyntaxKind::AttributeUsingPrefix)) {
            for (SyntaxElement part : SyntaxRef(e).elements())
                if (part.is_identifier())
                    s.prefix = part;
            continue;
        }
        if (e.is(SyntaxKind::AttributeList, SyntaxKind::GnuAttributeList)) {
            attribute_elements(SyntaxRef(e), gnu, s, visit);
            continue;
        }
        /* (`gnu ::` before it: its scope) */
        SyntaxElement scope = s.prefix;
        if (s.open && !s.current.name) {
            scope = s.current.scope;
            s.open = false;
        }
        attribute_finish(s, visit);
        /* attribute-token attribute-argument-clause, GNU's name ( ... );
           an attribute-scoped-token alone */
        if (e.is(SyntaxKind::Attribute, SyntaxKind::GnuAttribute,
                 SyntaxKind::AttributeScopedToken)) {
            AttributeTokens inner{.prefix = scope, .current = {}};
            SyntaxElement token = e;
            if (!e.is(SyntaxKind::AttributeScopedToken))
                token = e[0];
            if (token.is_token())
                inner.current = {.scope = scope, .name = token, .gnu = gnu};
            else
                attribute_elements(SyntaxRef(token), gnu, inner, visit);
            if (e.is(SyntaxKind::Attribute) && e.size() > 1)
                inner.current.arguments = e[1];
            if (e.is(SyntaxKind::GnuAttribute) && e.size() > 1)
                inner.current.arguments = e;
            inner.open = true;
            attribute_finish(inner, visit);
            continue;
        }
        visit(SyntaxAttribute{.other = e});
    }
}
/* whether a GNU specifier's part `attribute` is the keyword _Noreturn */
inline bool is_noreturn_keyword(SyntaxElement attribute)
{
    return attribute.is(SyntaxKind::GnuAttribute) &&
           attribute[0].extension_keyword() == ExtensionKeyword::Noreturn;
}
/* whether `specifier` is a __declspec ( ... ) */
inline bool is_declspec(SyntaxElement specifier)
{
    return specifier.is(SyntaxKind::GnuAttributeSpecifier) &&
           specifier[0].extension_keyword() == ExtensionKeyword::Declspec;
}
/* a visit of each attribute, marked as a __declspec's */
template <class Visit> struct MarkDeclspec {
    Visit &visit;
    void operator()(SyntaxAttribute a)
    {
        a.declspec = true;
        visit(a);
    }
};
/* each attribute of an attribute-specifier-seq, an attribute-specifier,
   GNU's, or an alignment-specifier ({}: none) */
template <class Visit> void each_attribute(SyntaxElement seq, Visit &visit)
{
    if (!seq || seq.is_token())
        return;
    if (seq.is(SyntaxKind::AttributeSpecifierSeq)) {
        for (SyntaxElement specifier : SyntaxRef(seq).elements())
            each_attribute(specifier, visit);
        return;
    }
    if (!seq.is(SyntaxKind::AttributeSpecifier,
                SyntaxKind::GnuAttributeSpecifier)) {
        visit(SyntaxAttribute{.other = seq});
        return;
    }
    /* (the parser keeps [[gnu::name]] as a GNU specifier too: GNU's
       __attribute__ is the one that begins with the keyword) */
    bool gnu = seq.is(SyntaxKind::GnuAttributeSpecifier) &&
               (seq[0].extension_keyword() == ExtensionKeyword::Attribute ||
                is_noreturn_keyword(seq[0]));
    AttributeTokens s{};
    if (is_declspec(seq)) {
        MarkDeclspec<Visit> declspec{visit};
        attribute_elements(SyntaxRef(seq), gnu, s, declspec);
        attribute_finish(s, declspec);
        return;
    }
    attribute_elements(SyntaxRef(seq), gnu, s, visit);
    attribute_finish(s, visit);
}
/* the one element between an attribute's argument parentheses ({}: none
   or several): of an attribute-argument-clause ( X ), or of GNU's name
   ( X ) */
inline SyntaxElement attribute_only_argument(SyntaxElement arguments)
{
    if (!arguments)
        return {};
    uint32_t open = 0;
    if (arguments.is(SyntaxKind::GnuAttribute))
        open = 1;
    if (arguments.size() != open + 3)
        return {};
    return arguments[open + 1];
}
/* a token of an attribute's argument that is a name, qualified or not */
template <class Push> struct AttributeName {
    Push &parts;
    bool global = false, named = false, other = false;
    void take(SyntaxElement e)
    {
        if (!e.is_token()) {
            for (SyntaxElement inner : SyntaxRef(e).elements())
                take(inner);
            return;
        }
        if (e.is(PreprocessingOpOrPunc::ColonColon)) {
            global = global || parts.empty();
            other = other || (!named && !parts.empty());
            named = false;
            return;
        }
        if (!e.is_identifier() || named) {
            other = true;
            return;
        }
        parts.append(e);
        named = true;
    }
};
/* the identifiers, in order, of the argument of an attribute that is one
   name, qualified or not; `global`: it begins with ::; false: it is
   none */
template <class Push>
bool attribute_argument_name(SyntaxElement arguments, Push &parts, bool &global)
{
    if (!arguments)
        return false;
    uint32_t open = 0;
    if (arguments.is(SyntaxKind::GnuAttribute))
        open = 1;
    AttributeName<Push> name{.parts = parts};
    for (uint32_t i = open + 1; i + 1 < arguments.size(); i++)
        name.take(arguments[i]);
    global = name.global;
    return name.named && !name.other;
}
/* [dcl.align]: the type-id or constant-expression of alignas ( ... ), {}
   for a pack expansion's */
inline SyntaxElement alignment_operand(AlignmentSpecifier a)
{
    if (a.size() < 4)
        return {};
    return a[2];
}
/* ... the `...` after it, a pack expansion's ([temp.variadic]/5) */
inline SyntaxElement alignment_ellipsis(AlignmentSpecifier a)
{
    if (a.size() < 5)
        return {};
    return a[3];
}
/* [stmt.pre]/1: attribute-specifier-seq_opt statement: the
   attribute-specifier-seq (or its one attribute-specifier) and the
   statement */
struct AttributedParts {
    SyntaxElement attributes, statement;
};
inline AttributedParts attributed_parts(AttributedStatement s)
{
    return {.attributes = s[0], .statement = s[s.size() - 1]};
}
/* [expr.cond]: the `?` of `condition ? then : otherwise` */
inline SyntaxElement conditional_question(ConditionalOperation e)
{
    return e[1];
}
/* [dcl.fct.def.delete]/1: the `delete` of a function-body
   `= delete ;` */
inline SyntaxElement deleted_keyword(FunctionBody body)
{
    return body[1];
}
/* [dcl.fct.def.default]/1: the `default` of a function-body
   `= default ;` */
inline SyntaxElement defaulted_keyword(FunctionBody body)
{
    return body[1];
}
/* [ext:clang_deleted_function_message] the string-literal of
   `= delete ( string-literal ) ;`, {} without one */
inline SyntaxElement deleted_message(FunctionBody body)
{
    if (body.size() == 6)
        return body[3];
    return {};
}
/* a return statement */
inline bool is_return(SyntaxElement statement)
{
    return !statement.is_token() && Jump::accepts(statement.kind()) &&
           jump_keyword(Jump(statement)) == StandardKeyword::Return;
}
/* [stmt.goto]/1: the identifier of goto identifier ; */
inline SyntaxElement goto_label(Jump jump)
{
    return jump[1];
}
/* [ext:gnu_labels_as_values]: the expression of goto * expression ; */
inline SyntaxElement computed_goto_operand(GnuComputedGoto s)
{
    return s[2];
}
/* [ext:gnu_local_labels]: the identifiers of __label__ a, b ; appended to
   `out` */
template <typename Out>
void local_label_identifiers(GnuLocalLabelDeclaration s, Out *out)
{
    for (SyntaxElement e : SyntaxRef(s).elements())
        if (e.is_token() && e.is_identifier())
            out->append(e);
        else if (!e.is_token())
            local_label_identifiers(GnuLocalLabelDeclaration(e), out);
}
/* [ext:gnu_asm_statements]: what an asm statement is written of */
struct AssemblyWords {
    bool volatile_ = false, inline_ = false, extended = false;
    /* the template's string-literal */
    SyntaxElement text;
};
/* one gnu-asm-operand, clobber or label, of the section `section` (1
   outputs, 2 inputs, 3 clobbers, 4 labels) */
struct AssemblyItem {
    uint32_t section = 0;
    /* an operand's [name], a label */
    SyntaxElement name;
    /* a constraint or clobber's string-literal */
    SyntaxElement string;
    SyntaxElement expression;
};
/* the statement read, each of its items appended to `out` ("::" begins two
   sections) */
template <typename Out>
AssemblyWords assembly_words(GnuAsmStatement s, Out *out)
{
    AssemblyWords words;
    uint32_t section = 0;
    bool open = false;
    for (SyntaxElement e : s.elements()) {
        if (e.is(PreprocessingOpOrPunc::LeftParenthesis)) {
            open = true;
        } else if (!open) {
            words.volatile_ =
                words.volatile_ || e.is(StandardKeyword::Volatile);
            words.inline_ = words.inline_ || e.is(StandardKeyword::Inline);
        } else if (e.is(PreprocessingOpOrPunc::RightParenthesis)) {
            break;
        } else if (!words.text) {
            words.text = e;
        } else if (e.is(PreprocessingOpOrPunc::Colon)) {
            section++;
        } else if (e.is(PreprocessingOpOrPunc::ColonColon)) {
            section += 2;
        } else if (!e.is_token()) {
            SyntaxRef operand(e);
            AssemblyItem item{.section = section};
            uint32_t first = 0;
            if (operand[0].is(PreprocessingOpOrPunc::LeftBracket)) {
                item.name = operand[1];
                first = 3;
            }
            item.string = operand[first];
            item.expression = operand[first + 2];
            out->append(item);
        } else if (section == 4 && e.is_identifier()) {
            out->append({.section = section, .name = e});
        } else if (section == 3 && !e.is(PreprocessingOpOrPunc::Comma)) {
            out->append({.section = section, .string = e});
        }
    }
    words.extended = section != 0;
    return words;
}
/* [ext:gnu_labels_as_values]: the identifier of && identifier */
inline SyntaxElement addressed_label(GnuLabelAddress e)
{
    return e[1];
}
/* [ext:gnu_statement_expressions]: the compound-statement of
   ( compound-statement ) */
inline CompoundStatement statement_expression_body(ParenthesizedOrThis e)
{
    return {e[1]};
}
/* return's expr-or-braced-init-list, {} without one */
inline SyntaxElement return_operand(Jump jump)
{
    if (jump.size() == 3)
        return jump[1];
    return {};
}

/* [dcl.decl]/4:
 *     ptr-operator:
 *         * attribute-specifier-seq_opt cv-qualifier-seq_opt
 *         nested-name-specifier * attribute-specifier-seq_opt cv-qualifier-seq_opt
 * the tokens after the `*`, in order: the parse keeps one qualifier as a
 * token of the ptr-operator and several in a cv-qualifier-seq node, and
 * takes an extension's qualifiers (__restrict, _Nonnull, ...) among them;
 * the attribute-specifier-seq, a node of its own, is not among them */
template <typename Out> void ptr_operator_qualifiers(PtrOperator op, Out *out)
{
    /* (`&` and `&&` have no qualifiers) */
    bool star = false;
    for (SyntaxElement e : op.elements()) {
        if (!star) {
            star = e.is(PreprocessingOpOrPunc::Star);
            continue;
        }
        if (e.is_token() || e.is(SyntaxKind::ClangPtrauthQualifier))
            out->append(e);
        else if (CvQualifierSeq::accepts(e.kind()))
            for (SyntaxElement qualifier : SyntaxRef(e).elements())
                out->append(qualifier);
    }
}

/* [dcl.decl]/4:
 *     noptr-declarator:
 *         ( ptr-declarator )
 * its ptr-declarator ({} for another noptr-declarator: the view takes
 * every form).  The parse keeps the parentheses of a noptr-declarator
 * with a suffix in the suffixed node itself, `( D1 ) suffix`, so the
 * node is parenthesized alone when it has nothing after the `)`.
 * [ext:gnu_attributes]: the attribute-specifiers after the `(` that make
 * another type are kept, `attributes` of them */
inline uint32_t parenthesis_attributes(SuffixedDeclarator d)
{
    uint32_t attributes = 0;
    if (d[0].is(PreprocessingOpOrPunc::LeftParenthesis))
        while (!d[1 + attributes].is_token() &&
               d[1 + attributes].is(SyntaxKind::GnuAttributeSpecifier))
            attributes++;
    return attributes;
}
/* ... the `i`th of them */
inline SyntaxElement parenthesis_attribute(SuffixedDeclarator d, uint32_t i)
{
    return d[1 + i];
}
inline SyntaxElement parenthesized_declarator(SuffixedDeclarator d)
{
    uint32_t attributes = parenthesis_attributes(d);
    if (!d[0].is(PreprocessingOpOrPunc::LeftParenthesis) ||
        d.size() != 3 + attributes)
        return {};
    return d[1 + attributes];
}

/* SyntaxFact::Plain's ptr-declarator or ptr-abstract-declarator: its
   ptr-operator and what is after it ({}: nothing) */
struct PlainPointer {
    PtrOperator ptr_operator;
    SyntaxElement inner;
};
inline PlainPointer plain_pointer(SyntaxElement declarator)
{
    PlainPointer parts;
    for (SyntaxElement e : declarator.elements())
        if (!e.is_token() && PtrOperator::accepts(e.kind()))
            parts.ptr_operator = PtrOperator(e);
        else
            parts.inner = e;
    return parts;
}

/* [dcl.name]/1: ptr-operator ptr-abstract-declarator_opt: the
 * ptr-operator, and the abstract-declarator after it (none when absent) */
inline PtrOperator abstract_ptr_operator(PointerAbstractDeclarator d)
{
    return {d[0]};
}
/* [dcl.name]/1: the ptr-operator of an abstract-pack-declarator written
   `&...` ({}: another form) */
inline SyntaxElement abstract_pack_operator(PtrAbstractDeclarator d)
{
    if (d.size() != 2 || !d[1].is(PreprocessingOpOrPunc::Ellipsis))
        return {};
    return d[0];
}
/* [ext:clang_unnamed_parenthesized_pack]: the `...` that ends the
   ptr-abstract-declarator in parentheses, however deep ({}: none) */
inline SyntaxElement parenthesized_pack(SyntaxRef declarator,
                                        bool inside = false)
{
    SyntaxElement found;
    for (SyntaxElement e : declarator.elements()) {
        if (e.is(PreprocessingOpOrPunc::LeftParenthesis))
            inside = true;
        else if (inside && e.is(PreprocessingOpOrPunc::Ellipsis))
            found = e;
        else if (!e.is_token() && !found &&
                 PtrAbstractDeclarator::accepts(e.kind()))
            found = parenthesized_pack(SyntaxRef(e), inside);
    }
    return found;
}
inline SyntaxElement abstract_inner(PointerAbstractDeclarator d)
{
    /* (an abstract-pack-declarator's `...` is none) */
    if (d.size() < 2 || d[1].is(PreprocessingOpOrPunc::Ellipsis))
        return {};
    return d[1];
}

/* [dcl.name]/1: ( ptr-abstract-declarator ) at the front of a
 * noptr-abstract-declarator, kept in its node as three elements */
inline SyntaxElement abstract_parenthesized(NoptrAbstractDeclarator d)
{
    if (!d[0].is(PreprocessingOpOrPunc::LeftParenthesis))
        return {};
    return d[1];
}

/* [dcl.decl]/5: `declarator-id: ..._opt id-expression`: whether the parse
 * keeps the ellipsis of a pack's in the noptr-declarator itself */
inline bool declares_pack(SuffixedDeclarator d)
{
    return d[0].is(PreprocessingOpOrPunc::Ellipsis);
}

/* [dcl.decl]/4: the position of a noptr-declarator's first suffix
 * (parameters-and-qualifiers or `[`): after its noptr-declarator, which
 * the parse keeps as three elements when parenthesized */
inline uint32_t first_declarator_suffix(SuffixedDeclarator d)
{
    if (declares_pack(d))
        return 2;
    if (d[0].is(PreprocessingOpOrPunc::LeftParenthesis))
        return 3 + parenthesis_attributes(d);
    return 1;
}

/* [dcl.decl]/4:
 *     noptr-declarator:
 *         noptr-declarator parameters-and-qualifiers
 * its noptr-declarator, read through parentheses written around it
 * (kept in this node: see parenthesized_declarator), which
 * [dcl.meaning]/6 gives the meaning of the declarator they enclose */
inline SyntaxElement declarator_before_parameters(SuffixedDeclarator d)
{
    if (d[0].is(PreprocessingOpOrPunc::LeftParenthesis) || declares_pack(d))
        return d[1 + parenthesis_attributes(d)];
    return d[0];
}

/* [dcl.meaning]/1: "A declarator contains exactly one declarator-id":
 * the identifier inside a declarator, through its suffixes, pointer
 * operators and parentheses ({} for another declarator-id, a
 * qualified-id or an operator's name) */
inline SyntaxElement declarator_id(SyntaxElement d)
{
    while (d && !d.is_identifier()) {
        if (d.is_token())
            return {};
        if (SuffixedDeclarator::accepts(d.kind())) {
            SuffixedDeclarator suffixed(d);
            SyntaxElement inner = parenthesized_declarator(suffixed);
            if (!inner)
                inner = declarator_before_parameters(suffixed);
            d = inner;
        } else if (PointerDeclarator::accepts(d.kind())) {
            PointerDeclarator pointer(d);
            d = pointer.ptr_declarator();
            if (!d)
                d = pointer.identifier();
        } else {
            return {};
        }
    }
    return d;
}

/* [ext:gnu_asm_labels], [ext:gnu_attributes]: `declarator gnu-asm-label_opt
   gnu-attribute-specifier-seq_opt`, or `gnu-attribute-specifier-seq
   declarator`: the declarator alone, a declarator that is not one as it is */
inline SyntaxElement declarator_of_gnu(SyntaxElement d)
{
    if (!d || d.is_token() || !d.is(SyntaxKind::GnuDeclarator))
        return d;
    for (SyntaxElement e : SyntaxRef(d).elements())
        if (e.is_token() || !e.is(SyntaxKind::GnuAttributeSpecifier))
            return e;
    return {};
}
/* ... the gnu-declarator, {} for another declarator */
inline SyntaxElement gnu_declarator(SyntaxElement d)
{
    if (d && !d.is_token() && d.is(SyntaxKind::GnuDeclarator))
        return d;
    return {};
}
/* the token after the operand of a postfix-expression with a suffix, which
   begins the suffix; {} where nothing follows that token */
inline SyntaxElement postfix_suffix_token(PostfixOperation written)
{
    if (written.size() > 2)
        return written[1];
    return {};
}
/* its gnu-attribute-specifiers (or a trailing-return-type declarator's) */
template <typename Out>
void gnu_attribute_specifiers(SyntaxElement gnu, Out *out)
{
    for (SyntaxElement e : SyntaxRef(gnu).elements())
        if (!e.is_token() && e.is(SyntaxKind::GnuAttributeSpecifier))
            out->append(e);
}
/* [ext:gnu_attributes]: the __attribute__s after a parameter's declarator;
   after a function declarator the parse keeps them with its parameters */
template <typename Out>
void trailing_gnu_attributes(SyntaxElement declarator, Out *out)
{
    if (declarator.is_token())
        return;
    gnu_attribute_specifiers(declarator, out);
    for (SyntaxElement e : SyntaxRef(declarator).elements()) {
        if (e.is_token())
            continue;
        if (ParametersAndQualifiers::accepts(e.kind()))
            gnu_attribute_specifiers(e, out);
        else if (Declarator::accepts(e.kind()) ||
                 PtrAbstractDeclarator::accepts(e.kind()))
            trailing_gnu_attributes(e, out);
    }
}
/* the one gnu-declarator of a declaration, {} without one (the parse keeps
   a list's in the list) */
inline SyntaxElement declared_gnu_declarator(SyntaxRef declaration)
{
    for (SyntaxElement e : declaration.elements())
        if (SyntaxElement gnu = gnu_declarator(e))
            return gnu;
    return {};
}
/* its gnu-asm-label, `__asm__ ( string-literal )`, {} without one, and the
   label's string-literal */
inline SyntaxElement gnu_asm_label(SyntaxElement gnu)
{
    for (SyntaxElement e : SyntaxRef(gnu).elements())
        if (!e.is_token() && e.is(SyntaxKind::GnuAsmLabel))
            return e;
    return {};
}
inline SyntaxElement asm_label_name(SyntaxElement label)
{
    return label[2];
}

/* [over.oper]/1: a declarator-id that is an operator-function-id, alone or
   after a nested-name-specifier */
inline OperatorFunctionId operator_declarator_id(SyntaxElement id)
{
    if (id && !id.is_token() && QualifiedId::accepts(id.kind()))
        id = QualifiedId(id).unqualified_id();
    if (!id || id.is_token() || !OperatorFunctionId::accepts(id.kind()))
        return {};
    return {id};
}

/* [over.literal]/1: a declarator-id that is a literal-operator-id */
inline LiteralOperatorId literal_declarator_id(SyntaxElement id)
{
    if (!id || id.is_token() || !LiteralOperatorId::accepts(id.kind()))
        return {};
    return {id};
}

/* [class.conv.fct]/1: a declarator-id that is a conversion-function-id,
   alone or after a nested-name-specifier */
inline ConversionFunctionId conversion_declarator_id(SyntaxElement id)
{
    if (id && !id.is_token() && QualifiedId::accepts(id.kind()))
        id = QualifiedId(id).unqualified_id();
    if (!id || id.is_token() || !ConversionFunctionId::accepts(id.kind()))
        return {};
    return {id};
}

/* [class.conv.fct]/1: a declarator `written` whose declarator-id is a
   conversion-function-id with declarators around its function's: that one
   ({}: not so), and whether an array's or a function's is among them */
struct WrappedConversion {
    SyntaxElement function;
    bool needs_name = false;
};
inline WrappedConversion wrapped_conversion(SyntaxElement written)
{
    WrappedConversion found;
    bool around = false;
    SyntaxElement d = written;
    SyntaxElement last;
    /* (the last declarator with a suffix, all before it around it) */
    while (d && !d.is_token()) {
        if (SuffixedDeclarator::accepts(d.kind())) {
            SuffixedDeclarator suffixed(d);
            SyntaxElement inner = parenthesized_declarator(suffixed);
            if (!inner) {
                if (last) {
                    around = true;
                    found.needs_name = true;
                }
                last = d;
                inner = declarator_before_parameters(suffixed);
            }
            d = inner;
        } else if (PointerDeclarator::accepts(d.kind())) {
            PointerDeclarator pointer(d);
            d = pointer.ptr_declarator();
            if (!d)
                return {};
            around = true;
            if (last)
                found.needs_name = true;
            last = {};
        } else {
            break;
        }
    }
    if (!around || !last || !conversion_declarator_id(d) ||
        !SuffixedDeclarator(last).parameters_and_qualifiers())
        return {};
    found.function = last;
    return found;
}

/*
 * [class.conv.fct]/1:
 *
 *     conversion-type-id:
 *         type-specifier-seq conversion-declarator_opt
 *     conversion-declarator:
 *         ptr-operator conversion-declarator_opt
 *
 * its type-specifier-seq, and its ptr-operators in order into `out`
 */
template <typename Out>
TypeSpecifierSeq conversion_type_parts(ConversionFunctionId id, Out *out)
{
    SyntaxElement type = id.conversion_type_id();
    if (!ConversionTypeWithDeclarator::accepts(type.kind()))
        return {type};
    ConversionTypeWithDeclarator with(type);
    SyntaxElement declarator = with.conversion_declarator();
    while (declarator &&
           PointerConversionDeclarator::accepts(declarator.kind())) {
        out->append(declarator[0]);
        declarator = declarator[1];
    }
    if (declarator)
        out->append(declarator);
    return with.type_specifier_seq();
}

/* [over.oper]/1: the operator an operator-function-id names, by its
   primary spelling: the punctuator after `operator` (the first of `()`
   and `[]`; Count: the keyword co_await); none for new and delete */
inline Optional<PreprocessingOpOrPunc>
operator_function_operator(OperatorFunctionId id)
{
    SyntaxElement token = id[1];
    if (!token || !token.is_token())
        return none_value;
    if (token.is(StandardKeyword::CoAwait))
        return PreprocessingOpOrPunc::Count;
    for (uint32_t i = 0;
         i < static_cast<uint32_t>(PreprocessingOpOrPunc::Count); i++) {
        auto op = static_cast<PreprocessingOpOrPunc>(i);
        if (token.is(op))
            return preprocessing_op_or_punc_primary(op);
    }
    return none_value;
}

/* [over.oper]/1: operator new, delete, new[] or delete[] (none: another
   operator's) */
struct AllocationFunctionWords {
    bool delete_ = false;
    bool array = false;
};
inline Optional<AllocationFunctionWords>
allocation_function_words(OperatorFunctionId id)
{
    SyntaxElement word = id[1];
    if (!word.is(StandardKeyword::New) && !word.is(StandardKeyword::Delete))
        return none_value;
    return AllocationFunctionWords{
        .delete_ = word.is(StandardKeyword::Delete),
        .array = id[2].is(PreprocessingOpOrPunc::LeftBracket)};
}

/* [class.dtor]/1: a declarator-id that is ~ class-name, alone or after a
   nested-name-specifier ({} for another) */
inline DestructorTypeId destructor_declarator_id(SyntaxElement id)
{
    if (!id || id.is_token())
        return {};
    if (QualifiedId::accepts(id.kind()))
        id = QualifiedId(id).unqualified_id();
    if (!id || id.is_token() || !DestructorTypeId::accepts(id.kind()))
        return {};
    return {id};
}

/* ... the name after its ~ */
inline SyntaxElement destroyed_name(DestructorTypeId destructor)
{
    return destructor[1];
}

/* [except.pre]/1: a handler-seq's handlers, in order (one handler alone is
   the node itself) */
template <class Frame> void handlers(SyntaxElement seq, Frame *out)
{
    if (seq.is(SyntaxKind::Handler)) {
        out->append(seq);
        return;
    }
    for (SyntaxElement one : SyntaxRef(seq).elements())
        out->append(one);
}
/* ... an exception-declaration that is an ellipsis */
inline bool catches_all(ExceptionDeclaration written)
{
    return !written.type_specifier_seq();
}

/* [expr.await]/1, [expr.yield]: the operand after co_await or co_yield */
inline SyntaxElement awaited_operand(AwaitExpression written)
{
    return written[1];
}
inline SyntaxElement yielded_operand(YieldExpression written)
{
    return written[1];
}

/* [stmt.return.coroutine]/1: a coroutine-return-statement's operand ({}
   without one) */
inline SyntaxElement co_returned_operand(CoroutineReturnStatement written)
{
    if (SyntaxRef(written).size() != 3)
        return {};
    return written[1];
}

/* [expr.throw]/1: a throw-expression's operand ({} without one) */
inline SyntaxElement thrown_operand(ThrowExpression written)
{
    return written[1];
}

/* [expr.prim.id.dtor]/1: the type named after the ~ of a member access's
   destructor name, and the nested-name-specifier before it (`type` empty:
   the member is no destructor's name) */
struct DestructorName {
    SyntaxElement type;
    NestedNameSpecifier qualifier;
};
inline DestructorName destructor_name(SyntaxElement member)
{
    DestructorName name{};
    DestructorTypeId id = destructor_declarator_id(member);
    if (!id)
        return name;
    name.type = id[1];
    if (QualifiedId::accepts(member.kind()))
        name.qualifier = QualifiedId(member).nested_name_specifier();
    return name;
}

/* [temp.names]/1: a simple-template-id, or an operator-function-id with a
   template-argument-list */
inline bool is_template_id(SyntaxElement written)
{
    return written && !written.is_token() &&
           (SimpleTemplateId::accepts(written.kind()) ||
            written.kind() == SyntaxKind::TemplateId);
}

/* [temp.names]/1: a qualified declarator-id's simple-template-id ({} for
   another) */
inline SyntaxElement template_declarator_id(QualifiedId id)
{
    SyntaxElement last = id.unqualified_id();
    if (!last || last.is_token() || !is_template_id(last))
        return {};
    return last;
}

/* [dcl.decl]/4: the noptr-declarator before a trailing-return-type */
inline SyntaxElement
declarator_before_trailing_return(TrailingReturnDeclarator d)
{
    return SyntaxElement(d)[0];
}

/* [dcl.meaning]/1: a declarator's declarator-id when it is a qualified-id
   or a template-id ({} for another declarator-id) */
inline SyntaxElement qualified_or_template_declarator_id(SyntaxElement d)
{
    while (d && !d.is_token()) {
        if (QualifiedId::accepts(d.kind()) || is_template_id(d))
            return d;
        if (TrailingReturnDeclarator::accepts(d.kind()))
            d = declarator_before_trailing_return(TrailingReturnDeclarator(d));
        else if (SuffixedDeclarator::accepts(d.kind())) {
            SuffixedDeclarator suffixed(d);
            SyntaxElement inner = parenthesized_declarator(suffixed);
            if (!inner)
                inner = declarator_before_parameters(suffixed);
            d = inner;
        } else if (PointerDeclarator::accepts(d.kind())) {
            d = PointerDeclarator(d).ptr_declarator();
        } else {
            return {};
        }
    }
    return {};
}
/* [dcl.meaning]/1, [dcl.fct]/1: the parameters-and-qualifiers after a
 * declarator's declarator-id, of the function it declares ({} for a
 * declarator of another entity) */
inline ParametersAndQualifiers declared_parameters(SyntaxElement d)
{
    d = declarator_of_gnu(d);
    while (d && !d.is_token()) {
        if (TrailingReturnDeclarator::accepts(d.kind())) {
            d = declarator_before_trailing_return(TrailingReturnDeclarator(d));
        } else if (SuffixedDeclarator::accepts(d.kind())) {
            SuffixedDeclarator suffixed(d);
            SyntaxElement inner = parenthesized_declarator(suffixed);
            if (!inner)
                inner = declarator_before_parameters(suffixed);
            if (!inner.is_token() &&
                (SuffixedDeclarator::accepts(inner.kind()) ||
                 PointerDeclarator::accepts(inner.kind()) ||
                 TrailingReturnDeclarator::accepts(inner.kind())))
                d = inner;
            else
                return suffixed.parameters_and_qualifiers();
        } else if (PointerDeclarator::accepts(d.kind())) {
            d = PointerDeclarator(d).ptr_declarator();
        } else {
            return {};
        }
    }
    return {};
}
/* ... a qualified-id alone */
inline QualifiedId qualified_declarator_id(SyntaxElement d)
{
    SyntaxElement id = qualified_or_template_declarator_id(d);
    if (!id || !QualifiedId::accepts(id.kind()))
        return {};
    return {id};
}

/*
 * [dcl.pre]/1:
 *
 *     simple-declaration:
 *         decl-specifier-seq init-declarator-list_opt ;
 *
 * the init-declarator-list ({} without one): the element after the
 * decl-specifier-seq
 */
/* [dcl.pre]/1: a structured binding declaration (or for-range-declaration),
   `[ identifier-list ]` (of one identifier without attributes, the identifier a token of the declaration) */
template <class Written> bool structured_binding(Written d)
{
    return d.has(SyntaxFact::StructuredBinding);
}

/* its [, where clang has the unnamed variable */
template <class Written> SyntaxElement structured_binding_bracket(Written d)
{
    for (SyntaxElement e : d.elements())
        if (e.is(PreprocessingOpOrPunc::LeftBracket))
            return e;
    return d;
}

/* the token after its [ */
template <class Written> SyntaxElement structured_binding_first(Written d)
{
    bool inside = false;
    for (SyntaxElement e : d.elements()) {
        if (inside)
            return e;
        inside = e.is(PreprocessingOpOrPunc::LeftBracket);
    }
    return d;
}

/* the ptr-operators before its [ that are no references: a `*` token or a
   PtrOperator */
template <class Written, class Out>
void structured_binding_pointers(Written d, Out *out)
{
    for (SyntaxElement e : d.elements()) {
        if (e.is(PreprocessingOpOrPunc::LeftBracket))
            break;
        if (e.is(PreprocessingOpOrPunc::Star) ||
            (!e.is_token() && e.kind() == SyntaxKind::PtrOperator))
            out->append(e);
    }
}

/* its identifiers, in order, each pack's after its `...`, and its
   ref-qualifier */
struct StructuredBindingParts {
    bool lvalue_reference = false, rvalue_reference = false;
    /* a ptr-operator that is no reference, before its [ */
    bool pointer = false;
};
template <class Written, class Out>
StructuredBindingParts structured_binding_parts(Written d, Out *out)
{
    StructuredBindingParts parts;
    bool inside = false;
    for (SyntaxElement e : d.elements()) {
        parts.lvalue_reference =
            parts.lvalue_reference || e.is(PreprocessingOpOrPunc::Ampersand);
        parts.rvalue_reference =
            parts.rvalue_reference ||
            e.is(PreprocessingOpOrPunc::AmpersandAmpersand);
        if (e.is(PreprocessingOpOrPunc::RightBracket))
            break;
        inside = inside || e.is(PreprocessingOpOrPunc::LeftBracket);
        parts.pointer =
            parts.pointer ||
            (!inside &&
             (e.is(PreprocessingOpOrPunc::Star) ||
              (!e.is_token() && e.kind() == SyntaxKind::PtrOperator)));
        if (inside && e.is(PreprocessingOpOrPunc::Ellipsis))
            out->ellipsis(e);
        if (inside && e.is_identifier())
            out->append(e);
    }
    if (auto list = d.identifier_list())
        for (SyntaxElement e : list.elements()) {
            if (e.is(PreprocessingOpOrPunc::Ellipsis))
                out->ellipsis(e);
            if (e.is_identifier())
                out->append(e);
            if (!e.is_token() && AttributeSpecifierSeq::accepts(e.kind()))
                out->attributed(e);
        }
    return parts;
}

/* [dcl.decl]/1: a single init-declarator's requires-clause, which the
   parse keeps beside its declarator in the declaration ({} without one) */
inline SyntaxElement simple_declaration_requires_clause(SimpleDeclaration d)
{
    for (SyntaxElement e : d.elements())
        if (!e.is_token() && e.kind() == SyntaxKind::RequiresClause)
            return e;
    return {};
}
/* the same of a member-declaration's one member-declarator */
inline SyntaxElement member_requires_clause(MemberSimpleDeclaration d)
{
    for (SyntaxElement e : d.elements())
        if (!e.is_token() && e.kind() == SyntaxKind::RequiresClause)
            return e;
    if (SyntaxElement one = d.member_declarator_list();
        one && !one.is_token() &&
        MemberDeclaratorWithParts::accepts(one.kind()))
        return MemberDeclaratorWithParts(one).requires_clause();
    return {};
}
inline SyntaxElement init_declarator_list(SimpleDeclaration d)
{
    /* (a declarator that is an identifier alone is a token of the
       declaration) */
    if (InitDeclaratorList list = d.init_declarator_list())
        return list;
    if (SyntaxElement gnu = declared_gnu_declarator(d))
        return gnu;
    return d.identifier();
}

/*
 * [dcl.fct]/3:
 *
 *     parameter-declaration-clause:
 *         parameter-declaration-list_opt ..._opt
 *         parameter-declaration-list , ...
 *
 * the parameter-declarations of a node of the clause (the parse gives a
 * clause or list of one as its parameter-declaration), in order; true when
 * the clause ends in the ellipsis
 */
template <typename Out>
inline bool parameter_declarations(SyntaxRef clause, Out *out)
{
    bool variadic = false;
    for (SyntaxElement e : clause.elements()) {
        /* (the parentheses, the commas and the ellipsis) */
        if (e.is_token()) {
            variadic |= e.is(PreprocessingOpOrPunc::Ellipsis);
            continue;
        }
        ParameterDeclarationClause(e).visit(Overloaded{
            [&](ParameterDeclarationClause list) {
                variadic |= parameter_declarations(SyntaxRef(list), out);
            },
            [&](ParameterDeclaration declaration) { out->append(declaration); },
        });
    }
    return variadic;
}

/*
 * [dcl.fct]/3, [temp.param]/1: a parameter-declaration's parts after its
 * decl-specifier-seq: the declarator when it is an identifier, another
 * (abstract-)declarator, the ellipsis of a pack, the = of a default
 * argument and its initializer-clause ({} for each absent)
 */
struct ParameterDeclarationParts {
    SyntaxElement identifier, declarator, ellipsis, equal, default_argument;
};
inline ParameterDeclarationParts
parameter_declaration_parts(ParameterDeclaration d)
{
    ParameterDeclarationParts parts{};
    bool after_specifiers = false;
    for (SyntaxElement e : d.elements()) {
        if (!after_specifiers) {
            after_specifiers =
                !e.is_token() && SyntaxRef(e) == d.decl_specifier_seq();
        } else if (parts.equal) {
            parts.default_argument = e;
            break;
        } else if (e.is(PreprocessingOpOrPunc::Equal)) {
            parts.equal = e;
        } else if (e.is(PreprocessingOpOrPunc::Ellipsis)) {
            parts.ellipsis = e;
        } else if (e.is_identifier()) {
            parts.identifier = e;
        } else {
            parts.declarator = e;
        }
    }
    return parts;
}

/* [dcl.fct]/21: whether its declarator has the ellipsis of a pack's */
inline bool declarator_with_ellipsis(SyntaxRef declarator)
{
    bool found = false;
    for (SyntaxElement e : declarator.elements()) {
        if (e.is(PreprocessingOpOrPunc::Ellipsis))
            found = true;
        else if (!e.is_token() && (Declarator::accepts(e.kind()) ||
                                   PtrAbstractDeclarator::accepts(e.kind())))
            found = found || declarator_with_ellipsis(SyntaxRef(e));
    }
    return found;
}

inline bool declares_pack(ParameterDeclaration d)
{
    ParameterDeclarationParts parts = parameter_declaration_parts(d);
    if (parts.ellipsis)
        return true;
    return parts.declarator && !parts.declarator.is_token() &&
           declarator_with_ellipsis(SyntaxRef(parts.declarator));
}

/* the last parameter-declaration of `list`, a node of a
   parameter-declaration-clause ({}: none) */
inline SyntaxElement last_parameter_declaration(SyntaxElement list)
{
    while (list && !list.is_token() &&
           !ParameterDeclaration::accepts(list.kind())) {
        SyntaxElement last;
        for (SyntaxElement e : SyntaxRef(list).elements())
            if (!e.is_token())
                last = e;
        list = last;
    }
    return list;
}

/* [dcl.fct]/22: the ellipsis of a clause that follows the last
   parameter-declaration without a comma ({}: none; the second of
   R(A......) is the function's, the parameter having its own) */
inline SyntaxElement adjoining_ellipsis(SyntaxRef clause)
{
    SyntaxElement last;
    for (SyntaxElement e : clause.elements()) {
        if (e.is(PreprocessingOpOrPunc::RightParenthesis))
            break;
        if (e.is(PreprocessingOpOrPunc::Ellipsis) &&
            !(!last || last.is(PreprocessingOpOrPunc::Comma) ||
              last.is(PreprocessingOpOrPunc::LeftParenthesis))) {
            SyntaxElement parameter = last_parameter_declaration(last);
            if (parameter && !parameter.is_token() &&
                declares_pack(ParameterDeclaration(parameter)))
                return {};
            return e;
        }
        last = e;
    }
    if (last && !last.is_token() &&
        ParameterDeclarationClause::accepts(last.kind()) &&
        !ParameterDeclaration::accepts(last.kind()))
        return adjoining_ellipsis(SyntaxRef(last));
    return {};
}

/* the `this` of an explicit object parameter, before the
   decl-specifier-seq ({} for none) */
inline SyntaxElement explicit_object(ParameterDeclaration d)
{
    for (SyntaxElement e : d.elements()) {
        if (e.is(StandardKeyword::This))
            return e;
        if (!e.is_token() && SyntaxRef(e) == d.decl_specifier_seq())
            break;
    }
    return {};
}

/* a parameter-declaration's identifier ({} for an unnamed one) */
inline SyntaxElement parameter_id(ParameterDeclaration d)
{
    ParameterDeclarationParts parts = parameter_declaration_parts(d);
    if (parts.identifier)
        return parts.identifier;
    return declarator_id(parts.declarator);
}

/* [expr.prim.id.qual]/1: a qualified-id's template-id, where it ends in
   one */
inline SyntaxElement template_of_qualified_id(QualifiedId written)
{
    SyntaxElement found;
    for (SyntaxElement e : written.elements())
        if (is_template_id(e))
            found = e;
    return found;
}

/* [temp.variadic]/5: a template-argument's type-id that is a pack
   expansion: its `...`, the last part (none: no expansion), and the
   pattern, a name when the type-id is a name and `...` alone */
struct ExpandedTypeId {
    SyntaxElement ellipsis, name;
};
inline ExpandedTypeId expanded_type_id(SyntaxElement type_id)
{
    ExpandedTypeId expanded{};
    /* (an expression's own ellipsis, a fold's or a call's, is not it) */
    if (type_id.is_token() || !TypeId::accepts(type_id.kind()))
        return expanded;
    uint32_t parts = 0;
    for (SyntaxElement part : SyntaxRef(type_id).elements()) {
        if (part.is(PreprocessingOpOrPunc::Ellipsis))
            expanded.ellipsis = part;
        else if (parts == 0 && !part.is_token())
            for (SyntaxElement name : SyntaxRef(part).elements())
                expanded.name = name;
        parts++;
    }
    if (parts != 2)
        expanded.name = SyntaxElement();
    return expanded;
}

/*
 * [namespace.udecl]/1:
 *
 *     using-declarator-list:
 *         using-declarator ..._opt
 *         using-declarator-list , using-declarator ..._opt
 *
 * a using-declaration's using-declarators, in order, and whether an
 * ellipsis follows each (a pack expansion)
 */
struct ListedUsing {
    UsingDeclarator written;
    bool pack = false;
    /* [ext:clang_using_declarator_attributes]: those written after it, GNU's
       and then the standard's (`more`: there were others too) */
    std::array<SyntaxElement, 2> attributes{};
    uint8_t attribute_count = 0;
    bool more = false;
};

/* each attribute-specifier of an attribute-specifier-seq, or the one alone */
template <typename Out> void attribute_specifiers(SyntaxElement seq, Out *out)
{
    if (!seq)
        return;
    if (seq.is_token() || !seq.is(SyntaxKind::AttributeSpecifierSeq)) {
        out->append(seq);
        return;
    }
    for (SyntaxElement e : SyntaxRef(seq).elements())
        out->append(e);
}

inline bool is_attribute_element(SyntaxElement e)
{
    return !e.is_token() && (e.kind() == SyntaxKind::AttributeSpecifierSeq ||
                             e.kind() == SyntaxKind::AttributeSpecifier ||
                             e.kind() == SyntaxKind::GnuAttributeSpecifier);
}

/* [dcl.attr.grammar]/1: whether an attribute-specifier-seq in double square
   brackets lists an attribute (`[[]]` does not) */
inline bool lists_standard_attribute(SyntaxElement e)
{
    if (e.is_token())
        return !e.is(PreprocessingOpOrPunc::LeftBracket) &&
               !e.is(PreprocessingOpOrPunc::RightBracket);
    if (e.kind() == SyntaxKind::GnuAttributeSpecifier)
        return false;
    bool found = false;
    for (SyntaxElement part : e.elements())
        found = found || lists_standard_attribute(part);
    return found;
}

/* [namespace.udecl]/1: the attribute-specifier-seq before `using` ({}:
   none; those after a using-declarator are its own) */
inline SyntaxElement using_leading_attributes(SyntaxRef declaration)
{
    for (SyntaxElement e : declaration.elements()) {
        if (is_attribute_element(e))
            return e;
        if (!e.is_token())
            break;
    }
    return {};
}

/* one element of a using-declaration or its list, into `out` */
template <typename Out> void using_part(SyntaxElement e, Out *out)
{
    if (e.is(PreprocessingOpOrPunc::Ellipsis) && !out->empty()) {
        ListedUsing last = (*out)[out->size() - 1];
        last.pack = true;
        out->set(out->size() - 1, last);
    } else if (!e.is_token() && e.kind() == SyntaxKind::UsingDeclarator) {
        out->append(ListedUsing{.written = UsingDeclarator(e)});
    } else if (is_attribute_element(e) && !out->empty()) {
        ListedUsing last = (*out)[out->size() - 1];
        if (last.attribute_count < last.attributes.size())
            last.attributes[last.attribute_count++] = e;
        else
            last.more = true;
        out->set(out->size() - 1, last);
    }
}

template <typename Out>
inline void using_declarators(SyntaxRef declaration, Out *out)
{
    for (SyntaxElement e : declaration.elements()) {
        if (!e.is_token() && e.kind() == SyntaxKind::UsingDeclaratorList) {
            for (SyntaxElement item : e.elements())
                using_part(item, out);
            continue;
        }
        using_part(e, out);
    }
}

/* [namespace.udecl]/1: a using-declarator's `typename` keyword */
inline bool using_declarator_typename(UsingDeclarator d)
{
    bool typename_ = false;
    for (SyntaxElement k : d.elements())
        typename_ = typename_ || k.keyword() == StandardKeyword::Typename;
    return typename_;
}

/* the items of a comma-separated list node (init-declarator-list,
   member-declarator-list, ...), in order, without the commas */
template <typename Out> void list_items(SyntaxRef list, Out *out)
{
    for (SyntaxElement e : list.elements())
        if (!e.is(PreprocessingOpOrPunc::Comma))
            out->append(e);
}

/*
 * [dcl.decl]/1:
 *
 *     init-declarator-list:
 *         init-declarator
 *         init-declarator-list , init-declarator
 *
 * its init-declarators, in order (a list of one is the init-declarator)
 */
template <typename Out> void init_declarators(SyntaxElement list, Out *out)
{
    if (list.is_token() || gnu_declarator(list)) {
        out->append(list);
        return;
    }
    InitDeclaratorList(list).visit(Overloaded{
        [&](InitDeclaratorList one) { out->append(one); },
        [&](InitDeclarators many) { list_items(many, out); },
    });
}

/*
 * [expr.post]/1:
 *
 *     expression-list:
 *         initializer-list
 *
 * a call's arguments, in order (a list of one is the argument; none: no
 * arguments)
 */
template <typename Out> void expression_list_items(SyntaxElement list, Out *out)
{
    if (!list)
        return;
    if (list.is_token()) {
        out->append(list);
        return;
    }
    ExpressionList(list).visit(Overloaded{
        [&](ExpressionList one) { out->append(one); },
        [&](InitializerClauses many) { list_items(many, out); },
    });
}

/* the identifier of a GNU attribute with arguments */
inline SyntaxElement gnu_attribute_name(SyntaxElement attribute)
{
    return attribute[0];
}

/* the elements between an attribute's argument parentheses, the commas too:
   tokens and bracketed balanced-tokens, of a GNU one expressions */
template <typename Out>
void attribute_argument_tokens(SyntaxElement arguments, Out *out)
{
    if (!arguments)
        return;
    uint32_t open = 0;
    if (arguments.is(SyntaxKind::GnuAttribute))
        open = 1;
    for (uint32_t i = open + 1; i + 1 < arguments.size(); i++) {
        SyntaxElement e = arguments[i];
        if (e.is(SyntaxKind::BalancedTokenSeq, SyntaxKind::InitializerList))
            for (SyntaxElement one : e.elements())
                out->append(one);
        else
            out->append(e);
    }
}

/* the elements between an attribute's argument parentheses, without the
   commas ({}: no arguments) */
template <typename Out>
void attribute_argument_items(SyntaxElement arguments, Out *out)
{
    if (!arguments)
        return;
    uint32_t open = 0;
    if (arguments.is(SyntaxKind::GnuAttribute))
        open = 1;
    for (uint32_t i = open + 1; i + 1 < arguments.size(); i++) {
        SyntaxElement e = arguments[i];
        if (InitializerList::accepts(e.kind()))
            expression_list_items(e, out);
        else if (!e.is(PreprocessingOpOrPunc::Comma))
            out->append(e);
    }
}

/*
 * [dcl.init]/1:
 *
 *     initializer:
 *         brace-or-equal-initializer
 *         '(' expression-list ')'
 *
 * the expressions between the parentheses, in order (a literal is a
 * token, which the view's typed reader does not give)
 */
template <typename Out>
void parenthesized_initializer_items(ParenthesizedInitializer list, Out *out)
{
    for (SyntaxElement e : SyntaxRef(list).elements())
        if (!e.is(PreprocessingOpOrPunc::LeftParenthesis) &&
            !e.is(PreprocessingOpOrPunc::RightParenthesis))
            expression_list_items(e, out);
}

/*
 * [dcl.init]/1:
 *
 *     braced-init-list:
 *         '{' initializer-list ','_opt '}'
 *         '{' designated-initializer-list ','_opt '}'
 *         '{' '}'
 *
 * the initializer-clauses of the first form, in order (none of { });
 * false for a designated-initializer-list ([ext:gnu_designated_initializers]
 * a GNU one too), whose items are not appended
 */
template <typename Out>
bool braced_init_list_items(BracedInitList list, Out *out)
{
    SyntaxElement elements = list.braced().elements();
    if (!elements)
        return true;
    if (!elements.is_token() && !InitializerList::accepts(elements.kind()))
        return false;
    expression_list_items(elements, out);
    return true;
}

/*
 * [dcl.init]/1:
 *
 *     brace-or-equal-initializer:
 *         = initializer-clause
 *         braced-init-list
 *
 * the initializer-clause after =, {} for another form
 */
inline SyntaxElement equal_initializer_clause(SyntaxElement initializer)
{
    if (initializer.is_token())
        return {};
    return BraceOrEqualInitializer(initializer)
        .visit(Overloaded{
            [](BraceOrEqualInitializer) -> SyntaxElement { return {}; },
            /* (the clause is the last element: a literal is a token) */
            [](EqualInitializer equal) -> SyntaxElement {
                return equal.back();
            },
        });
}

/*
 * [dcl.init]/1, [dcl.init.aggr]/3.1:
 *
 *     braced-init-list:
 *         '{' initializer-list ','_opt '}'
 *         '{' designated-initializer-list ','_opt '}'
 *         '{' '}'
 *     designated-initializer-clause:
 *         designator brace-or-equal-initializer
 *
 * the clauses of any of them in order, [ext:gnu_designated_initializers]'s
 * too: each the initializer-clause and, of a designated one, what
 * designates its element (list_designators reads it)
 */
struct ListClause {
    SyntaxElement item, designation;
    /* the ellipsis after it */
    SyntaxElement expansion = {};
    /* designated, by a braced-init-list with no = before it */
    bool direct = false;
};
/* [ext:gnu_designated_initializers]: a designation ends in its = or :, or a
   braced-init-list follows it */
inline bool precedes_braces(GnuDesignation designation)
{
    SyntaxElement last = designation.back();
    return !last.is(PreprocessingOpOrPunc::Equal) &&
           !last.is(PreprocessingOpOrPunc::Colon);
}
template <typename Out> void list_clauses(SyntaxRef node, Out *out)
{
    SyntaxElement designation;
    bool direct = false;
    for (SyntaxElement e : node.elements()) {
        if (e.is(PreprocessingOpOrPunc::LeftBrace) ||
            e.is(PreprocessingOpOrPunc::RightBrace) ||
            e.is(PreprocessingOpOrPunc::Comma))
            continue;
        if (e.is(PreprocessingOpOrPunc::Ellipsis)) {
            ListClause expanded = out->back();
            expanded.expansion = e;
            out->set(out->size() - 1, expanded);
            continue;
        }
        if (e.is_token()) {
            out->append({.item = e, .designation = designation});
            designation = {};
            continue;
        }
        if (InitializerClauses::accepts(e.kind()) ||
            DesignatedInitializers::accepts(e.kind()) ||
            GnuInitializerClauses::accepts(e.kind())) {
            list_clauses(SyntaxRef(e), out);
            continue;
        }
        if (DesignatedInitializerClause::accepts(e.kind())) {
            DesignatedInitializerClause clause(e);
            SyntaxElement item = clause.brace_or_equal_initializer();
            SyntaxElement equal = equal_initializer_clause(item);
            if (equal)
                item = equal;
            out->append({.item = item,
                         .designation = clause.designator(),
                         .direct = !equal});
            continue;
        }
        if (GnuDesignation::accepts(e.kind()) &&
            !BracedInitList::accepts(e.kind())) {
            designation = e;
            direct = precedes_braces(GnuDesignation(e));
            continue;
        }
        out->append({.item = e, .designation = designation, .direct = direct});
        designation = {};
        direct = false;
    }
}

/* [ext:clang_ptrauth_qualifier]: the expressions of __ptrauth(k, a, d) */
template <typename Out>
void ptrauth_arguments(ClangPtrauthQualifier written, Out *out)
{
    for (SyntaxElement e : written.elements(2))
        if (!e.is(PreprocessingOpOrPunc::Comma) &&
            !e.is(PreprocessingOpOrPunc::RightParenthesis))
            out->append(e);
}

/* [ext:clang_bit_int]: the N of _BitInt(N) (a literal is a token, which
   the view's constant_expression() cannot hold) */
inline SyntaxElement bit_int_width(ClangBitIntTypeSpecifier written)
{
    auto operands = written.elements(2);
    if (operands.begin() != operands.end())
        return *operands.begin();
    return {};
}

/* [dcl.spec.auto]: a placeholder-type-specifier's decltype ( auto ) */
inline bool is_decltype_auto(PlaceholderTypeSpecifier written)
{
    bool found = false;
    /* (a type-constraint's decltype(auto) is a specifier of its own
       inside) */
    for (SyntaxElement e : written.elements()) {
        found = found || e.is(StandardKeyword::Decltype);
        if (!e.is_token() && PlaceholderTypeSpecifier::accepts(e.kind()))
            found = found || is_decltype_auto(PlaceholderTypeSpecifier(e));
    }
    return found;
}

/*
 * [dcl.init.aggr]:
 *
 *     designator:
 *         . identifier
 *
 * [ext:gnu_designated_initializers]: `[ index ]`, `[ first ... last ]`,
 * several of them, and `identifier :`
 */
struct DesignatorParts {
    SyntaxElement identifier, first, last;
};
template <typename Out>
void list_designators(SyntaxElement designation, Out *out)
{
    if (designation.is_identifier()) {
        out->append({.identifier = designation});
        return;
    }
    if (designation.is_token())
        return;
    if (Designator::accepts(designation.kind())) {
        DesignatorParts parts;
        for (SyntaxElement e : SyntaxRef(designation).elements()) {
            if (e.is(PreprocessingOpOrPunc::Dot) ||
                e.is(PreprocessingOpOrPunc::LeftBracket) ||
                e.is(PreprocessingOpOrPunc::RightBracket) ||
                e.is(PreprocessingOpOrPunc::Ellipsis))
                continue;
            if (SyntaxRef(designation)[0].is(PreprocessingOpOrPunc::Dot))
                parts.identifier = e;
            else if (!parts.first)
                parts.first = e;
            else
                parts.last = e;
        }
        out->append(parts);
        return;
    }
    for (SyntaxElement e : SyntaxRef(designation).elements())
        list_designators(e, out);
}

/*
 * [class.base.init]/1:
 *
 *     ctor-initializer:
 *         ':' mem-initializer-list
 *     mem-initializer:
 *         mem-initializer-id '(' expression-list_opt ')'
 *         mem-initializer-id braced-init-list
 *     mem-initializer-id:
 *         class-or-decltype
 *         identifier
 *
 * one mem-initializer's parts: its id when an identifier (else `other`),
 * and its parenthesized expression-list (the expressions, appended by
 * mem_initializer_arguments) or braced-init-list
 */
struct MemInitializerParts {
    /* `id`: the mem-initializer-id; `identifier`: one that is a name
       alone */
    SyntaxElement at, id, identifier, arguments, braced;
    bool parenthesized = false, expansion = false, other = false;
};
inline MemInitializerParts mem_initializer_parts(SyntaxElement e)
{
    MemInitializerParts parts{.at = e};
    MemInitializer written(e);
    SyntaxElement id;
    if (auto with = written.parenthesized()) {
        id = with.id();
        parts.arguments = with.arguments();
        parts.parenthesized = true;
    } else if (auto braced = written.braced()) {
        id = braced.id();
        parts.braced = braced.list();
    } else {
        parts.other = true;
    }
    parts.id = id;
    if (!id)
        parts.other = true;
    else if (id.is_identifier())
        parts.identifier = id;
    for (SyntaxElement k : SyntaxRef(written).elements())
        if (k.is(PreprocessingOpOrPunc::Ellipsis))
            parts.expansion = true;
    return parts;
}
/* the mem-initializers of a ctor-initializer, in order */
template <typename Out> void mem_initializers(CtorInitializer written, Out *out)
{
    written.mem_initializer_list().visit(Overloaded{
        [&](MemInitializerList one) {
            out->append(mem_initializer_parts(one));
        },
        [&](MemInitializers many) {
            for (SyntaxElement e : SyntaxRef(many).elements()) {
                if (e.is(PreprocessingOpOrPunc::Ellipsis)) {
                    (*out)[out->size() - 1].expansion = true;
                } else if (!e.is(PreprocessingOpOrPunc::Comma)) {
                    out->append(mem_initializer_parts(e));
                }
            }
        },
    });
}

/*
 * [stmt.expr]/1:
 *
 *     expression-statement:
 *         expression_opt ;
 *
 * its expression; none: a null statement
 */
inline SyntaxElement expression_statement_operand(ExpressionStatement written)
{
    for (SyntaxElement e : SyntaxRef(written).elements())
        if (!e.is(PreprocessingOpOrPunc::Semicolon))
            return e;
    return {};
}
/* [dcl.init]/1: whether the braced-init-list `written` is {} */
inline bool is_empty_braces(SyntaxElement written)
{
    if (!written.is(SyntaxKind::BracedInitList))
        return false;
    uint32_t items = 0;
    for (SyntaxElement e : SyntaxRef(written).elements())
        if (!e.is(PreprocessingOpOrPunc::LeftBrace) &&
            !e.is(PreprocessingOpOrPunc::RightBrace))
            items++;
    return items == 0;
}
/* whether the parser reported an error in place of `written`: it left
   nothing there, or the tokens */
inline bool in_error(SyntaxElement written)
{
    return !written || written.is(SyntaxKind::Erroneous);
}
/* the identifiers among the tokens of an Erroneous declaration or statement
   that read as a declarator's name: after a type's last token or a
   declarator's operator, before what follows a declarator-id */
class DeclaredTokens
{
  public:
    explicit DeclaredTokens(SyntaxElement written)
        : at(SyntaxRef(written).first_token().index()),
          end(SyntaxRef(written).end_token().index())
    {
    }

    SyntaxElement next()
    {
        while (at + 1 < end) {
            SyntaxElement before = token(at), name = token(at + 1);
            SyntaxElement after;
            if (at + 2 < end)
                after = token(at + 2);
            at++;
            if (name.is_identifier() && introduces(before) && follows(after))
                return name;
        }
        return {};
    }

  private:
    static SyntaxElement token(uint32_t i)
    {
        return SyntaxElement::from_token(TokenIndex(i));
    }
    static bool introduces(SyntaxElement e)
    {
        return e.is_identifier() || e.keyword() != StandardKeyword::None ||
               e.is(PreprocessingOpOrPunc::Star) ||
               e.is(PreprocessingOpOrPunc::Ampersand) ||
               e.is(PreprocessingOpOrPunc::AmpersandAmpersand) ||
               e.is(PreprocessingOpOrPunc::Greater);
    }
    static bool follows(SyntaxElement e)
    {
        return !e || e.is(PreprocessingOpOrPunc::Semicolon) ||
               e.is(PreprocessingOpOrPunc::Equal) ||
               e.is(PreprocessingOpOrPunc::Comma) ||
               e.is(PreprocessingOpOrPunc::LeftBracket) ||
               e.is(PreprocessingOpOrPunc::LeftParenthesis) ||
               e.is(PreprocessingOpOrPunc::LeftBrace);
    }

    uint32_t at, end;
};

/* a production whose statements and member-declarations the parser recovers
   at, each in error alone */
inline bool recovers_within(SyntaxKind kind)
{
    switch (kind) {
    case SyntaxKind::MemberSpecification:
    case SyntaxKind::StatementSeq:
    case SyntaxKind::CompoundStatement:
    case SyntaxKind::LabeledStatement:
    case SyntaxKind::SelectionStatement:
    case SyntaxKind::IterationStatement:
        return true;
    default:
        return false;
    }
}
/* whether nothing under `written` is what the parser reported: a
   member-declaration in error is left out of its class, which is analysed
   without it, and a statement out of its block */
inline bool parsed_completely(Scratch &scratch, Declaration written)
{
    ScratchFrame<SyntaxElement> work(scratch);
    work.append(SyntaxRef(written));
    /* (a list walked as it grows: a tree is as deep as its source is
       nested) */
    for (uint32_t i = 0; i < work.size(); i++) {
        SyntaxElement next = work[i];
        if (next.is(SyntaxKind::Erroneous))
            return false;
        if (next.is_token())
            continue;
        bool recovers = recovers_within(next.kind());
        for (SyntaxElement child : SyntaxRef(next).elements())
            if (!(recovers && child.is(SyntaxKind::Erroneous)))
                work.append(child);
    }
    return true;
}

/* [expr.post]: a postfix-expression that ends with arguments */
inline bool ends_with_arguments(SyntaxElement written)
{
    if (!written.is(SyntaxKind::PostfixExpression))
        return false;
    PostfixExpression postfix(written);
    return postfix[postfix.size() - 1].is(
        PreprocessingOpOrPunc::RightParenthesis);
}

/* whether every statement under `written` was parsed */
inline bool statements_parsed(Scratch &scratch, SyntaxElement written)
{
    ScratchFrame<SyntaxElement> work(scratch);
    work.append(written);
    for (uint32_t i = 0; i < work.size(); i++) {
        if (work[i].is(SyntaxKind::Erroneous))
            return false;
        if (work[i].is_token())
            continue;
        for (SyntaxElement child : SyntaxRef(work[i]).elements())
            work.append(child);
    }
    return true;
}

/* what the parse kept as tokens of the block `written` (a template's, whose
   statements it did not finish), if anything */
inline SyntaxElement unparsed_statements(CompoundStatement written)
{
    for (SyntaxElement e : written.elements())
        if (e.is(SyntaxKind::Unparsed))
            return e;
    return {};
}
/* [temp.res]/5: what a statement the parse kept as tokens reads as, a
   declaration whose type is `first`::...::name without typename (none:
   another): the tokens `first` :: name declarator-name */
struct UntypedDeclaration {
    SyntaxElement first, name;
};
inline UntypedDeclaration untyped_declaration(SyntaxElement written)
{
    UntypedDeclaration found;
    if (!written.is(SyntaxKind::Unparsed))
        return found;
    uint32_t position = 0;
    SyntaxElement first, last;
    SyntaxRef kept(written);
    for (uint32_t t = kept.first_token().index(); t < kept.end_token().index();
         t++) {
        SyntaxElement e = SyntaxElement::from_token(TokenIndex(t));
        bool odd = position++ % 2 != 0;
        if (odd && e.is(PreprocessingOpOrPunc::ColonColon))
            continue;
        /* (two names with no :: between them) */
        if (odd && position > 3 && e.is_identifier())
            return {.first = first, .name = last};
        if (odd || !e.is_identifier())
            break;
        if (!first)
            first = e;
        last = e;
    }
    return found;
}
/* [expr.prim.id.qual]: the qualified names among the tokens the parse kept
   of a declaration or statement, before any brace, whose names are
   identifiers alone */
class KeptQualifiedNames
{
  public:
    explicit KeptQualifiedNames(SyntaxElement written)
        : at(SyntaxRef(written).first_token().index()), begin(at),
          end(SyntaxRef(written).end_token().index())
    {
    }
    /* the next one's names into `names`; false: there is none (`same`:
       whether two identifiers are one) */
    template <typename Same>
    bool next(OwnedArray<SyntaxElement> &names, Same same)
    {
        names.resize(0);
        for (; at < end; at++) {
            SyntaxElement e = token(at);
            if (e.is(PreprocessingOpOrPunc::LeftBrace))
                break;
            bool rooted = e.is(PreprocessingOpOrPunc::ColonColon);
            uint32_t from = at + static_cast<uint32_t>(rooted);
            if (from + 1 >= end || !token(from).is_identifier() ||
                (!rooted &&
                 !token(from + 1).is(PreprocessingOpOrPunc::ColonColon)) ||
                continues(at))
                continue;
            global = rooted;
            uint32_t first = at;
            read(from, names);
            /* (a template's parameters are in no scope here) */
            if (named_before(names[0], first, same))
                continue;
            return true;
        }
        return false;
    }
    /* whether the name begins with ::, and whether its last name is before
       a :: too */
    bool global = false;
    bool qualifies = false;

  private:
    static SyntaxElement token(uint32_t index)
    {
        return SyntaxElement::from_token(TokenIndex(index));
    }
    /* whether what is before `index` is part of the name there */
    bool continues(uint32_t index) const
    {
        if (index == begin)
            return false;
        SyntaxElement before = token(index - 1);
        return before.is(PreprocessingOpOrPunc::ColonColon) ||
               before.is(PreprocessingOpOrPunc::Dot) ||
               before.is(PreprocessingOpOrPunc::Arrow) ||
               (token(index).is(PreprocessingOpOrPunc::ColonColon) &&
                (before.is(PreprocessingOpOrPunc::Greater) ||
                 before.is(PreprocessingOpOrPunc::RightParenthesis)));
    }
    void read(uint32_t from, OwnedArray<SyntaxElement> &names)
    {
        at = from;
        for (qualifies = true; qualifies && at < end; at += 2) {
            if (!token(at).is_identifier())
                return;
            names.append(token(at));
            qualifies = at + 1 < end &&
                        token(at + 1).is(PreprocessingOpOrPunc::ColonColon);
        }
        at -= 2;
    }
    template <typename Same>
    bool named_before(SyntaxElement name, uint32_t index, Same same) const
    {
        for (uint32_t i = begin; i < index; i++)
            if (token(i).is_identifier() && same(token(i), name))
                return true;
        return false;
    }
    uint32_t at, begin, end;
};
/* [dcl.type.simple]: the unqualified name written as the type of a declaration
   the parse kept as tokens, before a declarator's name ({}: it begins
   otherwise) */
inline SyntaxElement kept_type_name(SyntaxElement written)
{
    SyntaxRef kept(written);
    uint32_t end = kept.end_token().index();
    for (uint32_t t = kept.first_token().index(); t + 1 < end; t++) {
        SyntaxElement e = SyntaxElement::from_token(TokenIndex(t));
        switch (e.keyword()) {
        case StandardKeyword::Typedef:
        case StandardKeyword::Extern:
        case StandardKeyword::Static:
        case StandardKeyword::Const:
        case StandardKeyword::Volatile:
            continue;
        default:
            break;
        }
        if (e.is_identifier() &&
            SyntaxElement::from_token(TokenIndex(t + 1)).is_identifier())
            return e;
        break;
    }
    return {};
}
/* [temp.names]/3: the name before a `<` that begins a statement the parse
   kept as tokens ({}: it begins otherwise) */
inline SyntaxElement name_before_less(SyntaxElement written)
{
    if (!written.is(SyntaxKind::Unparsed))
        return {};
    SyntaxRef kept(written);
    uint32_t first = kept.first_token().index();
    if (first + 1 >= kept.end_token().index())
        return {};
    SyntaxElement name = SyntaxElement::from_token(TokenIndex(first));
    SyntaxElement less = SyntaxElement::from_token(TokenIndex(first + 1));
    if (!name.is_identifier() || !less.is(PreprocessingOpOrPunc::Less))
        return {};
    return name;
}

/* [ext:gnu_statement_expressions]: the last statement of `written` when it
   is an expression-statement with an expression */
inline Optional<ExpressionStatement>
last_expression_statement(CompoundStatement written)
{
    Optional<ExpressionStatement> last;
    for (Statement s : written.statement_seq().statements()) {
        last = none_value;
        if (ExpressionStatement::accepts(s.kind()))
            last = ExpressionStatement(s);
    }
    if (last && !expression_statement_operand(*last))
        return none_value;
    return last;
}

/* [dcl.type.simple]/1: "nested-name-specifier 'template'_opt
   simple-template-id": its simple-template-id (none: a type-name) */
inline SimpleTemplateId qualified_template_id(SimpleTypeName written)
{
    for (uint32_t i = 0; i < written.size(); i++) {
        SyntaxElement child = written[i];
        if (!child.is_token() && SimpleTemplateId::accepts(child.kind()))
            return {child};
    }
    return {};
}

/* [expr.prim.id]: an unqualified-id's parts: what names it (an identifier,
   operator-function-id or conversion-function-id) and, of a template-id,
   its template-argument-list */
struct UnqualifiedName {
    SyntaxElement name, arguments;
    bool template_id = false;
};
inline UnqualifiedName unqualified_name(SyntaxElement written)
{
    if (!written || written.is_token())
        return {.name = written};
    if (SimpleTemplateId::accepts(written.kind())) {
        SimpleTemplateId id(written);
        return {.name = id.template_id().name(),
                .arguments = id.template_id().arguments(),
                .template_id = true};
    }
    if (written.kind() != SyntaxKind::TemplateId)
        return {.name = written};
    UnqualifiedName parts{.template_id = true};
    bool opened = false;
    for (SyntaxElement e : written.elements()) {
        if (!opened) {
            if (e.is(PreprocessingOpOrPunc::Less))
                opened = true;
            else if (!e.is(StandardKeyword::Template))
                parts.name = e;
            continue;
        }
        /* ([temp.names]/3: the > of a list that is empty may be the first
           of a >> or >>=, or a >='s) */
        if (!e.is(PreprocessingOpOrPunc::Greater) &&
            !e.is(PreprocessingOpOrPunc::GreaterGreater) &&
            !e.is(PreprocessingOpOrPunc::GreaterEqual) &&
            !e.is(PreprocessingOpOrPunc::GreaterGreaterEqual))
            parts.arguments = e;
        break;
    }
    return parts;
}

/* [temp.mem]/1: a member template's member-declaration (none: its
   declaration is another kind, TemplateDeclaration::declaration's) */
inline MemberSimpleDeclaration
templated_member_declaration(TemplateDeclaration written)
{
    for (uint32_t i = 0; i < written.size(); i++) {
        SyntaxElement child = written[i];
        if (!child.is_token() && MemberSimpleDeclaration::accepts(child.kind()))
            return {child};
    }
    return {};
}

/* [temp.pre]/1: the declaration a template-declaration templates, a class's
   member-declaration too ({} for a concept-definition) */
inline SyntaxElement templated_declaration(TemplateDeclaration written)
{
    if (MemberSimpleDeclaration member = templated_member_declaration(written))
        return member;
    for (SyntaxElement child : written.elements())
        if (!child.is_token() &&
            ClangFriendTypeDeclaration::accepts(child.kind()))
            return child;
    if (Declaration declaration = written.declaration())
        return declaration;
    return {};
}

/* [temp.expl.spec]/1: the declaration of an explicit-specialization, in a
   class a member-declaration */
inline SyntaxElement specialized_declaration(ExplicitSpecialization written)
{
    for (SyntaxElement child : written.elements())
        if (!child.is_token() && MemberSimpleDeclaration::accepts(child.kind()))
            return child;
    return written.declaration();
}

/* [class.mem]/1: the member-declarators of a member-declaration, one that
   is an identifier alone a token of the declaration */
template <typename Out>
void member_declarators(MemberSimpleDeclaration written, Out *out)
{
    if (MemberDeclaratorList list = written.member_declarator_list())
        list.visit(Overloaded{
            [&](MemberDeclaratorList one) { out->append(one); },
            [&](MemberDeclarators many) { list_items(many, out); },
        });
    else if (SyntaxElement id = written.identifier())
        out->append(id);
    else if (SyntaxElement gnu = declared_gnu_declarator(written))
        out->append(gnu);
}

/* [ext:clang_later_edition_features]: one type of C++26's
   friend-type-declaration, and the ellipsis after it */
struct FriendTypeSpecifier {
    DeclSpecifierSeq specifiers;
    SyntaxElement ellipsis;
};

template <typename Out>
void friend_type_specifiers(ClangFriendTypeDeclaration written, Out *out)
{
    FriendTypeSpecifier one;
    for (SyntaxElement e : written.elements()) {
        if (e.is(PreprocessingOpOrPunc::Ellipsis)) {
            one.ellipsis = e;
        } else if (e.is_token()) {
            out->append(one);
            one = {};
        } else {
            one.specifiers = DeclSpecifierSeq(e);
        }
    }
}

/* [dcl.fct.spec]/1: explicit ( constant-expression ) */
inline SyntaxElement explicit_condition(ExplicitSpecifier e)
{
    return e[2];
}

/* [temp.deduct.guide]/1:
 *
 *     deduction-guide:
 *         explicit-specifier_opt template-name '(' parameter-declaration-clause ')' '->' simple-template-id ';'
 */
struct DeductionGuideParts {
    /* the keyword alone, or an explicit-specifier with a condition */
    SyntaxElement attributes, explicit_, name;
    ParametersAndQualifiers parameters;
    SimpleTemplateId id;
    RequiresClause requires_clause;
};
inline DeductionGuideParts deduction_guide_parts(DeductionGuide written)
{
    DeductionGuideParts parts{};
    for (SyntaxElement e : SyntaxRef(written).elements()) {
        if (e.is_identifier())
            parts.name = e;
        else if (e.is(StandardKeyword::Explicit) ||
                 (e.is_node() && ExplicitSpecifier::accepts(e.kind())))
            parts.explicit_ = e;
        else if (e.is_node() && ParametersAndQualifiers::accepts(e.kind()))
            parts.parameters = ParametersAndQualifiers(e);
        else if (e.is_node() && SimpleTemplateId::accepts(e.kind()))
            parts.id = SimpleTemplateId(e);
        else if (e.is_node() && RequiresClause::accepts(e.kind()))
            parts.requires_clause = RequiresClause(e);
        else if (e.is_node())
            parts.attributes = e;
    }
    return parts;
}

/* [ext:gnu_extension_keyword]: what follows __extension__ */
inline SyntaxElement extended(SyntaxElement written)
{
    return written[1];
}
/* ... and what is before it: __extension__, or an ignored inline or static */
inline SyntaxElement extension_prefix(SyntaxElement written)
{
    return written[0];
}

/* [ext:gnu_va_arg]: __builtin_va_arg ( assignment-expression , type-id ) */
struct GnuVaArgParts {
    SyntaxElement list, type;
};
inline GnuVaArgParts va_arg_parts(SyntaxElement written)
{
    return {.list = written[2], .type = written[4]};
}

/* [ext:clang_bit_cast]: the assignment-expression, a token alone too */
inline SyntaxElement bit_cast_operand(ClangBitCastExpression written)
{
    return written[4];
}

/* [ext:gnu_compound_literals]: ( type-id ) braced-init-list */
struct CompoundLiteralParts {
    SyntaxElement type, list;
};
inline CompoundLiteralParts compound_literal(GnuCompoundLiteral written)
{
    return {.type = written[1], .list = written[3]};
}

/* [ext:clang_source_location]: the builtin's name */
inline SyntaxElement location_builtin(ClangSourceLocationExpression written)
{
    return written[0];
}

/* [ext:microsoft_uuidof]: the type-id or expression, a token alone too */
inline SyntaxElement uuidof_operand(MicrosoftUuidofExpression written)
{
    return written[2];
}

/* [ext:clang_convertvector]: the assignment-expression, a token alone
   too */
inline SyntaxElement converted_vector(ClangConvertvectorExpression written)
{
    return written[2];
}

/* [ext:clang_generic_selection]: the type-id or expression that controls it,
   and an association's type (none: default) and expression */
struct GenericSelectionParts {
    SyntaxElement control;
};
inline GenericSelectionParts generic_selection(ClangGenericSelection written)
{
    return {.control = written[2]};
}
/* its associations, among its tokens */
inline SyntaxElements generic_associations(ClangGenericSelection written)
{
    return written.elements();
}
struct GenericAssociationParts {
    SyntaxElement type, result;
};
inline GenericAssociationParts generic_association(SyntaxElement written)
{
    SyntaxRef association(written);
    GenericAssociationParts parts{.type = {}, .result = association[2]};
    if (association[0].is(SyntaxKind::TypeId))
        parts.type = association[0];
    return parts;
}

/* [ext:gnu_offsetof] one step of a member-designator: a member's name, or
   the expression between brackets */
struct OffsetofStep {
    SyntaxElement part;
    bool subscript = false;
};

template <class List>
void offsetof_steps(GnuOffsetofExpression written, List &steps)
{
    /* __builtin_offsetof ( type-id , the designator ) */
    bool in_designator = false;
    bool subscript = false;
    for (SyntaxElement part : SyntaxRef(written).elements()) {
        if (!in_designator)
            in_designator = part.is(PreprocessingOpOrPunc::Comma);
        else if (part.is(PreprocessingOpOrPunc::LeftBracket))
            subscript = true;
        else if (subscript || part.is_identifier()) {
            steps.append({.part = part, .subscript = subscript});
            subscript = false;
        }
    }
}

/* [temp.explicit]/2: "An explicit instantiation declaration begins with
   the extern keyword" */
inline bool explicit_instantiation_declaration(ExplicitInstantiation written)
{
    return written[0].is(StandardKeyword::Extern);
}

/*
 * [dcl.decl]/1:
 *
 *     init-declarator:
 *         declarator initializer_opt
 *         declarator requires-clause
 *
 * its parts (a declarator alone is the init-declarator)
 */
struct InitDeclaratorParts {
    SyntaxElement declarator, initializer, requires_clause;
    /* the gnu-declarator the declarator is in */
    SyntaxElement gnu;
};
inline InitDeclaratorParts init_declarator_parts(SyntaxElement d)
{
    InitDeclaratorParts parts{.declarator = declarator_of_gnu(d),
                              .initializer = {},
                              .requires_clause = {},
                              .gnu = gnu_declarator(d)};
    if (d.is_token() || parts.gnu)
        return parts;
    InitDeclarator(d).visit(Overloaded{
        [&](InitDeclarator) {},
        [&](DeclaratorWithInitializer with) {
            /* (an identifier declarator is a token of the node) */
            parts.declarator = with.identifier();
            if (Declarator declarator = with.declarator())
                parts.declarator = declarator;
            else if (gnu_declarator(with[0])) {
                parts.gnu = with[0];
                parts.declarator = declarator_of_gnu(with[0]);
            }
            parts.initializer = with.initializer();
            parts.requires_clause = with.requires_clause();
        },
    });
    return parts;
}

/*
 * [namespace.def]/1:
 *
 *     named-namespace-definition:
 *         'inline'_opt 'namespace' attribute-specifier-seq_opt identifier '{' namespace-body '}'
 *     namespace-body:
 *         declaration-seq_opt
 *
 * the leading inline, the attribute-specifier-seq ({} without one), and
 * the declarations of the namespace-body (none for an empty one)
 */
inline bool namespace_is_inline(SyntaxRef definition)
{
    return definition[0].is(StandardKeyword::Inline);
}
/* [namespace.unnamed]/1: its attribute-specifier-seq (none: {}) */
inline SyntaxElement
unnamed_namespace_attributes(UnnamedNamespaceDefinition definition)
{
    SyntaxElement found;
    for (SyntaxElement e : definition.elements())
        if (!e.is_token() && AttributeSpecifierSeq::accepts(e.kind()))
            found = e;
    return found;
}
/* [namespace.alias]/1: the identifier a namespace-alias-definition declares */
inline SyntaxElement namespace_alias(NamespaceAliasDefinition definition)
{
    SyntaxElement first;
    for (SyntaxElement e : definition.elements())
        if (e.is_identifier() && !first)
            first = e;
    return first;
}
/* ... and the namespace-name it is a synonym for: a
   qualified-namespace-specifier without a nested-name-specifier is its
   identifier alone */
inline SyntaxElement aliased_namespace(NamespaceAliasDefinition definition)
{
    if (auto qualified = definition.qualified_namespace_specifier())
        return qualified.identifier();
    SyntaxElement last;
    for (SyntaxElement e : definition.elements())
        if (e.is_identifier())
            last = e;
    return last;
}
/* (a namespace-body is a declaration-seq: one of its kinds) */
template <class Definition>
inline Optional<DeclarationSeq> namespace_declarations(Definition definition)
{
    if (NamespaceBody body = definition.namespace_body())
        return DeclarationSeq(SyntaxRef(body));
    return none_value;
}

/*
 * [namespace.def]/1:
 *
 *     nested-namespace-definition:
 *         'namespace' enclosing-namespace-specifier '::' 'inline'_opt identifier '{' namespace-body '}'
 *     enclosing-namespace-specifier:
 *         identifier
 *         enclosing-namespace-specifier '::' 'inline'_opt identifier
 *
 * its namespaces, outermost first: each identifier and whether inline
 * precedes it
 */
struct NestedNamespace {
    SyntaxElement identifier;
    bool inline_ = false;
};
template <typename Out>
inline void nested_namespaces(SyntaxRef written, Out *out)
{
    bool inline_ = false;
    for (SyntaxElement e : written.elements()) {
        if (e.is(PreprocessingOpOrPunc::LeftBrace))
            return;
        /* (the one node before the '{': the enclosing-namespace-specifier,
           the grammar's recursion) */
        if (!e.is_token()) {
            nested_namespaces(SyntaxRef(e), out);
            continue;
        }
        if (e.is(StandardKeyword::Inline))
            inline_ = true;
        if (e.is_identifier()) {
            out->append({.identifier = e, .inline_ = inline_});
            inline_ = false;
        }
    }
}

/* whether `e` is written as one token */
inline bool is_one_token(SyntaxElement e)
{
    return e.is_token() || e.first_token() + 1 == e.end_token();
}

/* [expr.prim.paren]/1: the expression inside every pair of parentheses
 * written around `e` (`e` itself when there are none) */
inline SyntaxElement without_parentheses(SyntaxElement e)
{
    while (e && !e.is_token() && ParenthesizedOrThis::accepts(e.kind())) {
        auto inner = ParenthesizedOrThis(e).parenthesized();
        if (!inner)
            return e;
        e = inner.expression();
    }
    return e;
}

/* [temp.constr.normal]/1: the same of a constraint-expression written as
   any expression (a concept's, a nested-requirement's), through
   parentheses */
template <typename Out>
inline bool expression_operands(SyntaxElement written, bool *and_, Out *out)
{
    SyntaxElement e = without_parentheses(written);
    if (e.is_token())
        return false;
    *and_ = LogicalAndOperation::accepts(e.kind());
    if (!*and_ && !LogicalOrOperation::accepts(e.kind()))
        return false;
    for (SyntaxElement part : e.elements())
        if (!part.is(PreprocessingOpOrPunc::BarBar) &&
            !part.is(PreprocessingOpOrPunc::AmpersandAmpersand))
            out->append(part);
    return true;
}

/*
 * [dcl.pre]/1:
 *
 *     static_assert-declaration:
 *         static_assert ( constant-expression ) ;
 *         static_assert ( constant-expression , string-literal ) ;
 *
 * the constant-expression, a node or one token: the element after the
 * `(` (the view reads a node alone, and a one-token condition's
 * string-literal wrong)
 */
/* [temp.concept]/1: a concept-definition's concept-name, the
   identifier after `concept` */
inline SyntaxElement concept_name(ConceptDefinition d)
{
    for (SyntaxElement e : d.elements())
        if (e.is_identifier())
            return e;
    return {};
}
/*
 * [temp.pre]/1:
 *
 *     constraint-logical-or-expression:
 *         constraint-logical-and-expression
 *         constraint-logical-or-expression || constraint-logical-and-expression
 *     constraint-logical-and-expression:
 *         primary-expression
 *         constraint-logical-and-expression && primary-expression
 *
 * the operands of one of these nodes, in order; false (none appended) for
 * another element
 */
template <typename Out>
inline bool constraint_operands(SyntaxElement written, bool *and_, Out *out)
{
    if (written.is_token() ||
        (written.kind() != SyntaxKind::ConstraintLogicalOrExpression &&
         written.kind() != SyntaxKind::ConstraintLogicalAndExpression))
        return false;
    *and_ = written.kind() == SyntaxKind::ConstraintLogicalAndExpression;
    for (SyntaxElement e : written.elements())
        if (!e.is(PreprocessingOpOrPunc::BarBar) &&
            !e.is(PreprocessingOpOrPunc::AmpersandAmpersand))
            out->append(e);
    return true;
}
/* [temp.pre]/1: a requires-clause's constraint-logical-or-expression,
   the element after `requires` (a token when it is one) */
inline SyntaxElement requires_clause_expression(RequiresClause d)
{
    bool after = false;
    for (SyntaxElement e : d.elements()) {
        if (after)
            return e;
        after = e.is(StandardKeyword::Requires);
    }
    return {};
}
/* [expr.prim.req.nested]/1: a nested-requirement's constraint-expression,
   the element after `requires` (a token when it is one) */
inline SyntaxElement nested_requirement_expression(NestedRequirement d)
{
    bool after = false;
    for (SyntaxElement e : d.elements()) {
        if (after)
            return e;
        after = e.is(StandardKeyword::Requires);
    }
    return {};
}
/* [ext:clang_later_edition_features]: the attributes after its name */
inline SyntaxElement concept_attributes(ConceptDefinition d)
{
    bool named = false;
    for (SyntaxElement e : d.elements()) {
        if (e.is(PreprocessingOpOrPunc::Equal))
            break;
        if (named)
            return e;
        named = e.is_identifier();
    }
    return {};
}
/* [temp.concept]/1: a concept-definition's constraint-expression, the
   element after `=` (a token when it is one) */
inline SyntaxElement concept_constraint(ConceptDefinition d)
{
    bool equal = false;
    for (SyntaxElement e : d.elements()) {
        if (equal)
            return e;
        equal = e.is(PreprocessingOpOrPunc::Equal);
    }
    return {};
}
inline SyntaxElement static_assert_condition(StaticAssertDeclaration d)
{
    bool open = false;
    for (SyntaxElement e : d.elements()) {
        if (open)
            return e;
        open = e.is(PreprocessingOpOrPunc::LeftParenthesis);
    }
    return {};
}
/* the string-literal (adjacent ones are one token): the element after
 * the `,`, {} without one */
inline SyntaxElement static_assert_message(StaticAssertDeclaration d)
{
    bool comma = false;
    for (SyntaxElement e : d.elements()) {
        if (comma)
            return e;
        comma = e.is(PreprocessingOpOrPunc::Comma);
    }
    return {};
}

/* [expr.ass]/1:
 *     assignment-expression:
 *         logical-or-expression assignment-operator initializer-clause
 * its parts ({} when the node holds other than three) */
struct AssignmentParts {
    SyntaxElement left, op, right;
};
inline AssignmentParts assignment_parts(Assignment a)
{
    if (a.size() != 3)
        return {};
    return {.left = a[0], .op = a[1], .right = a[2]};
}

/* [ext:clang_type_traits]: a type transformation's keyword and its
   type-id ("__remove_cv ( type-id )") */
struct TypeTransformationParts {
    SyntaxElement keyword, operand;
};
inline TypeTransformationParts
type_transformation_parts(ClangTypeTransformation e)
{
    return {.keyword = e[0], .operand = e[2]};
}

/* [ext:clang_type_traits]: keyword ( type-id , type-id ... ): the keyword,
 * the arguments between the parentheses appended to `out`; their count */
inline SyntaxElement type_trait_keyword(ClangTypeTraitExpression e)
{
    return e[0];
}
inline uint32_t type_trait_arguments(ClangTypeTraitExpression e,
                                     ScratchFrame<SyntaxElement> &out)
{
    uint32_t count = 0;
    bool inside = false;
    for (SyntaxElement element : e.elements()) {
        if (!inside) {
            inside = element.is(PreprocessingOpOrPunc::LeftParenthesis);
            continue;
        }
        if (element.is(PreprocessingOpOrPunc::Comma) ||
            element.is(PreprocessingOpOrPunc::RightParenthesis))
            continue;
        out.append(element);
        count++;
    }
    return count;
}

/*
 * [expr.unary.noexcept]:
 *
 *     noexcept-expression:
 *         noexcept ( expression )
 *
 * the expression: the element after the `(`
 */
inline SyntaxElement noexcept_operand(NoexceptExpression e)
{
    bool open = false;
    for (SyntaxElement element : e.elements()) {
        if (open)
            return element;
        open = element.is(PreprocessingOpOrPunc::LeftParenthesis);
    }
    return {};
}

/* [diff.cpp17.except]/1: `spec` is throw ( ) */
inline bool is_empty_throw(SyntaxElement spec)
{
    if (spec.is_token())
        return false;
    for (SyntaxElement element : spec.elements())
        return element.is(StandardKeyword::Throw);
    return false;
}

/* C++14's [except.spec]/1: a dynamic-exception-specification's type-ids,
   each with whether an ellipsis follows it */
struct ExceptionType {
    SyntaxElement type;
    bool pack = false;
};
template <class Types> void exception_types(SyntaxElement spec, Types *types)
{
    ExceptionType pending;
    for (SyntaxElement element : spec.elements()) {
        if (element.is(PreprocessingOpOrPunc::Ellipsis)) {
            pending.pack = true;
            continue;
        }
        if (pending.type)
            types->append(pending);
        pending = {};
        if (element.is(SyntaxKind::TypeIdList))
            exception_types(element, types);
        else if (element.is_node() && TypeId::accepts(element.kind()))
            pending.type = element;
    }
    if (pending.type)
        types->append(pending);
}
/*
 * [except.spec]/1:
 *
 *     noexcept-specifier:
 *         noexcept ( constant-expression )
 *         noexcept
 *
 * and throw ( ), which the parse keeps as one ([diff.cpp17.except]/1);
 * another dynamic-exception-specification is a node of its own: `spec`'s
 * constant-expression ({} without one)
 */
inline SyntaxElement noexcept_argument(SyntaxElement spec)
{
    if (spec.is_token())
        return {};
    bool open = false;
    for (SyntaxElement element : spec.elements()) {
        if (open && element.is(PreprocessingOpOrPunc::RightParenthesis))
            return {};
        if (open)
            return element;
        open = element.is(PreprocessingOpOrPunc::LeftParenthesis);
    }
    return {};
}

/*
 * The readers below name what a rule takes from a node whose view (the
 * generated syntax-views.h) does not: a token child, or the run of a
 * node's items.  A list is read through a named reader of its items, a
 * single child through a named reader of it; rules/ reads no child by its
 * position (syntax-audit.clang-tidy, vcc-sema-raw-syntax).
 */

/*
 * [class.pre]/1:
 *
 *     class-head:
 *         class-key attribute-specifier-seq_opt class-head-name class-virt-specifier_opt base-clause_opt
 *         class-key attribute-specifier-seq_opt base-clause_opt
 *
 * its class-key
 */
inline SyntaxElement class_key(ClassHead head)
{
    return head[0];
}

/*
 * [dcl.type.elab]/1:
 *
 *     elaborated-type-specifier:
 *         class-key attribute-specifier-seq_opt nested-name-specifier_opt identifier
 *
 * its class-key
 */
inline SyntaxElement class_key(ElaboratedClassSpecifier written)
{
    return written[0];
}

/*
 * [class.mem]/1:
 *
 *     member-specification:
 *         member-declaration member-specification_opt
 *         access-specifier : member-specification_opt
 *
 * its items in order: member-declarations, and an access-specifier's
 * keyword and colon as tokens
 */
inline SyntaxElements member_specification_items(MemberSpecification written)
{
    return written.elements();
}

/*
 * [class.mem]/1:
 *
 *     member-declarator:
 *         declarator virt-specifier-seq_opt pure-specifier_opt
 *         declarator requires-clause
 *         declarator brace-or-equal-initializer_opt
 *         identifier_opt attribute-specifier-seq_opt ':' constant-expression brace-or-equal-initializer_opt
 *
 * of one with more than a declarator: its declarator (an identifier alone
 * is a token; none of an unnamed bit-field), a bit-field's width and its
 * initializer, the rest named by the view
 */
struct MemberDeclaratorParts {
    SyntaxElement declarator, width;
    /* [class.mem]/10: its default member initializer, or none */
    BraceOrEqualInitializer initializer;
    /* the virt-specifier-seq: a node, or its one virt-specifier as a
       token */
    SyntaxElement virt_specifiers;
    /* a bit-field's attribute-specifier-seqs: after its identifier, and
       [ext:gnu_attributes] after its width */
    SyntaxElement attributes, attributes_after_width;
    bool bit_field = false;
};
inline MemberDeclaratorParts
member_declarator_parts(MemberDeclaratorWithParts d)
{
    MemberDeclaratorParts parts{};
    bool first = true;
    for (SyntaxElement e : d.elements()) {
        if (e.is(PreprocessingOpOrPunc::Colon)) {
            parts.bit_field = true;
            continue;
        }
        if (!e.is_token() && BraceOrEqualInitializer::accepts(e.kind())) {
            parts.initializer = BraceOrEqualInitializer(e);
            continue;
        }
        if (!e.is_token() && AttributeSpecifierSeq::accepts(e.kind())) {
            if (parts.width)
                parts.attributes_after_width = e;
            else
                parts.attributes = e;
            continue;
        }
        if ((!e.is_token() && VirtSpecifierSeq::accepts(e.kind())) ||
            (!first && !parts.bit_field && e.is_identifier()))
            parts.virt_specifiers = e;
        else if (parts.bit_field && !parts.width)
            parts.width = e;
        else if (first && (e.is_identifier() ||
                           (!e.is_token() && Declarator::accepts(e.kind()))))
            parts.declarator = e;
        first = false;
    }
    return parts;
}
/* the identifier a member-declarator declares ({}: an operator's name or a
   qualified-id, or an unnamed bit-field) */
inline SyntaxElement member_declarator_id(SyntaxElement member)
{
    SyntaxElement d = declarator_of_gnu(member);
    if (d && !d.is_token() && MemberDeclaratorWithParts::accepts(d.kind()))
        d = member_declarator_parts(MemberDeclaratorWithParts(d)).declarator;
    return declarator_id(d);
}

/*
 * [class.derived]/1:
 *
 *     base-clause:
 *         : base-specifier-list
 *     base-specifier:
 *         attribute-specifier-seq_opt class-or-decltype
 *         attribute-specifier-seq_opt virtual access-specifier_opt class-or-decltype
 *         attribute-specifier-seq_opt access-specifier virtual_opt class-or-decltype
 *     class-or-decltype:
 *         nested-name-specifier_opt type-name
 *         nested-name-specifier template simple-template-id
 *         decltype-specifier
 *
 * one base-specifier's parts: its access-specifier (a keyword token, or
 * none), virtual, and a class named by an identifier after a
 * nested-name-specifier or none; `other` for any other form (an
 * attribute, a template-id, decltype, a pack expansion)
 */
struct BaseSpecifierParts {
    SyntaxElement at, access, nested_name_specifier, identifier;
    /* [temp.names]: a class template's simple-template-id, in place of
       the identifier */
    SimpleTemplateId template_id;
    /* [class.derived]/1: a decltype-specifier as class-or-decltype */
    SyntaxElement decltype_specifier;
    /* [temp.variadic]/5.2: a pack expansion's */
    SyntaxElement ellipsis;
    bool virtual_ = false, other = false;
};
inline BaseSpecifierParts base_specifier_parts(SyntaxElement e)
{
    BaseSpecifierParts parts{.at = e};
    if (e.is_token()) {
        if (e.is_identifier())
            parts.identifier = e;
        else
            parts.other = true;
        return parts;
    }
    if (DecltypeSpecifier::accepts(e.kind()) ||
        PlaceholderTypeSpecifier::accepts(e.kind())) {
        parts.decltype_specifier = e;
        return parts;
    }
    BaseSpecifier(e).visit(Overloaded{
        [&](BaseSpecifier) { parts.other = true; },
        [&](SimpleTemplateId t) { parts.template_id = t; },
        [&](QualifiedClassName named) {
            parts.nested_name_specifier = named.nested_name_specifier();
            parts.identifier = named.identifier();
            for (SyntaxElement k : named.elements())
                if (!k.is_token() && SimpleTemplateId::accepts(k.kind()))
                    parts.template_id = SimpleTemplateId(k);
            if (!parts.identifier && !parts.template_id)
                parts.other = true;
        },
        [&](AnnotatedBaseSpecifier annotated) {
            if (annotated.attribute_specifier_seq())
                parts.other = true;
            for (SyntaxElement k : annotated.elements()) {
                if (!k.is_token())
                    continue;
                if (k.keyword() == StandardKeyword::Virtual)
                    parts.virtual_ = true;
                else if (k.keyword() == StandardKeyword::Public ||
                         k.keyword() == StandardKeyword::Protected ||
                         k.keyword() == StandardKeyword::Private)
                    parts.access = k;
                else if (k.is(PreprocessingOpOrPunc::Ellipsis))
                    parts.ellipsis = k;
            }
            parts.identifier = annotated.identifier();
            if (ClassOrDecltype named = annotated.class_or_decltype()) {
                BaseSpecifierParts inner = base_specifier_parts(named);
                parts.nested_name_specifier = inner.nested_name_specifier;
                parts.identifier = inner.identifier;
                parts.template_id = inner.template_id;
                parts.decltype_specifier = inner.decltype_specifier;
                parts.other = parts.other || inner.other;
            }
        },
    });
    return parts;
}
/* the base-specifiers of a base-clause, in order, each with the ellipsis
   after it */
template <typename Out> void base_specifiers(BaseClause clause, Out *out)
{
    if (SyntaxElement one = clause.identifier()) {
        out->append(base_specifier_parts(one));
        return;
    }
    for (SyntaxElement e : clause.elements())
        if (e.is(SyntaxKind::PlaceholderTypeSpecifier)) {
            out->append(base_specifier_parts(e));
            return;
        }
    BaseSpecifierList list = clause.base_specifier_list();
    auto in_list = [&](SyntaxRef many) {
        BaseSpecifierParts parts;
        for (SyntaxElement e : many.elements()) {
            if (e.is(PreprocessingOpOrPunc::Comma)) {
                out->append(parts);
                parts = {};
            } else if (e.is(PreprocessingOpOrPunc::Ellipsis)) {
                parts.ellipsis = e;
            } else {
                parts = base_specifier_parts(e);
            }
        }
        out->append(parts);
    };
    list.visit(Overloaded{
        [&](BaseSpecifierList one) { out->append(base_specifier_parts(one)); },
        [&](BaseSpecifiers many) { in_list(many); },
    });
}

/*
 * [dcl.link]/2:
 *
 *     linkage-specification:
 *         extern string-literal { declaration-seq_opt }
 *         extern string-literal declaration
 *
 * what it contains: the declaration-seq, braced (none for `{}`), or the
 * declaration
 */
struct LinkageBody {
    SyntaxElement contained;
    bool braced = false;
};
template <typename Written>
    requires std::same_as<Written, LinkageSpecification> ||
             std::same_as<Written, ExportDeclaration>
LinkageBody linkage_body(Written written)
{
    LinkageBody body;
    for (SyntaxElement e : written.elements()) {
        if (e.is(PreprocessingOpOrPunc::LeftBrace))
            body.braced = true;
        if (!e.is_token())
            body.contained = e;
    }
    return body;
}

/* [module.unit]/2: "A module interface unit is a module unit whose
   module-declaration starts with export-keyword" */
inline bool is_interface(ModuleDeclaration written)
{
    for (SyntaxElement e : written.elements())
        return e.is(StandardKeyword::Export);
    return false;
}

/* [module.unit]/1: the identifier that is the whole module-name, after the
   module-keyword or import-keyword (an identifier in phase 7 too); none
   when the module-name is of several */
template <typename Written>
    requires std::same_as<Written, ModuleDeclaration> ||
             std::same_as<Written, ModuleImportDeclaration>
SyntaxElement module_identifier(Written written)
{
    SyntaxElement keyword;
    for (SyntaxElement e : written.elements())
        if (e.is_identifier()) {
            if (keyword)
                return e;
            keyword = e;
        }
    return {};
}

/*
 * [dcl.decl]/4:
 *
 *     ptr-operator:
 *         * attribute-specifier-seq_opt cv-qualifier-seq_opt
 *         & attribute-specifier-seq_opt
 *         && attribute-specifier-seq_opt
 *
 * its `*`, `&` or `&&`
 */
inline SyntaxElement ptr_operator_token(PtrOperator op)
{
    return op[0];
}

/* an element of `e` is one of these keywords, or `e` is */
inline bool has_keyword(SyntaxElement e,
                        std::initializer_list<StandardKeyword> any)
{
    bool found = false;
    if (e.is_token()) {
        for (StandardKeyword k : any)
            found = found || e.keyword() == k;
        return found;
    }
    for (SyntaxElement child : e.elements())
        found = found || (child.is_token() && has_keyword(child, any));
    return found;
}
inline bool has_parameters(SyntaxElement e)
{
    if (e.is_token())
        return false;
    if (ParametersAndQualifiers::accepts(e.kind()))
        return true;
    bool found = false;
    for (SyntaxElement child : e.elements())
        found = found || has_parameters(child);
    return found;
}
/* [class.mem]: whether a member-declaration, which was refused, may
   declare a non-static data member or a virtual function (a pointer to
   function is taken for a function) */
inline bool may_change_layout(MemberSimpleDeclaration written)
{
    SyntaxElement specifiers = written.decl_specifier_seq();
    if (!specifiers || has_keyword(specifiers, {StandardKeyword::Typedef,
                                                StandardKeyword::Friend,
                                                StandardKeyword::Static}))
        return false;
    if (has_keyword(specifiers, {StandardKeyword::Virtual}))
        return true;
    return !has_parameters(written.member_declarator_list());
}

/*
 * [dcl.decl]/4:
 *
 *     parameters-and-qualifiers:
 *         ( parameter-declaration-clause ) cv-qualifier-seq_opt
 *             ref-qualifier_opt noexcept-specifier_opt attribute-specifier-seq_opt
 *
 * its ref-qualifier, `&` or `&&` (none without one)
 */
inline SyntaxElement ref_qualifier(ParametersAndQualifiers written)
{
    for (SyntaxElement e : written.elements())
        if (e.is(PreprocessingOpOrPunc::Ampersand) ||
            e.is(PreprocessingOpOrPunc::AmpersandAmpersand))
            return e;
    return {};
}

/* a function declarator's dynamic-exception-specification (of C++14), {}
   without one */
inline SyntaxElement
dynamic_exception_specification(ParametersAndQualifiers written)
{
    for (SyntaxElement e : written.elements())
        if (!e.is_token() &&
            e.kind() == SyntaxKind::DynamicExceptionSpecification)
            return e;
    return {};
}

/*
 * [dcl.fct]/1: parameters-and-qualifiers' cv-qualifier-seq: a
 * cv-qualifier-seq node, or its one cv-qualifier, which the parse keeps as
 * a token of parameters-and-qualifiers (none without one)
 */
inline SyntaxElement cv_qualifier_seq(ParametersAndQualifiers written)
{
    bool closed = false;
    for (SyntaxElement e : written.elements()) {
        if (e.is(PreprocessingOpOrPunc::RightParenthesis)) {
            closed = true;
            continue;
        }
        if (closed && e.kind() == SyntaxKind::CvQualifierSeq)
            return e;
        if (closed && e.is_token() &&
            (e.is(StandardKeyword::Const) || e.is(StandardKeyword::Volatile) ||
             e.extension_keyword() == ExtensionKeyword::Unaligned))
            return e;
    }
    return {};
}

/* the cv-qualifiers of parameters-and-qualifiers' cv-qualifier-seq, in
   order, into `out` */
inline void cv_qualifiers(ParametersAndQualifiers written,
                          ScratchFrame<SyntaxElement> *out)
{
    SyntaxElement seq = cv_qualifier_seq(written);
    if (!seq)
        return;
    if (seq.is_token()) {
        out->append(seq);
        return;
    }
    for (SyntaxElement qualifier : SyntaxRef(seq).elements())
        out->append(qualifier);
}

/*
 * [dcl.decl]/4, [dcl.name]/1: a suffix after a noptr-declarator or a
 * noptr-abstract-declarator: an array's `[ constant-expression_opt ]`,
 * parameters-and-qualifiers, or what the parse keeps there that is
 * neither (an attribute-specifier-seq after a declarator-id,
 * [dcl.attr.grammar]/5, and GNU attributes, [ext:gnu_attributes])
 */
struct DeclaratorSuffix {
    enum class Kind : uint8_t {
        Array,
        Parameters,
        Other,
    };
    Kind kind = Kind::Other;
    /* the `[`, the parameters-and-qualifiers, or the other element */
    SyntaxElement start;
    /* an array's constant-expression (none for `[]`) */
    SyntaxElement bound;
};
template <typename Out>
void declarator_suffixes_from(SyntaxRef written, uint32_t first, Out *out)
{
    for (uint32_t at = first; at < written.size(); at++) {
        SyntaxElement e = written[at];
        if (e.is(PreprocessingOpOrPunc::LeftBracket)) {
            DeclaratorSuffix suffix{
                .kind = DeclaratorSuffix::Kind::Array, .start = e, .bound = {}};
            at++;
            if (!written[at].is(PreprocessingOpOrPunc::RightBracket)) {
                suffix.bound = written[at];
                at++;
            }
            out->append(suffix);
        } else if (!e.is_token() &&
                   ParametersAndQualifiers::accepts(e.kind())) {
            out->append({.kind = DeclaratorSuffix::Kind::Parameters,
                         .start = e,
                         .bound = {}});
        } else {
            out->append({.kind = DeclaratorSuffix::Kind::Other,
                         .start = e,
                         .bound = {}});
        }
    }
}
/* the suffixes of a declarator, in order */
template <typename Out> void declarator_suffixes(SuffixedDeclarator d, Out *out)
{
    declarator_suffixes_from(d, first_declarator_suffix(d), out);
}
/* the suffixes of a noptr-abstract-declarator, after its parenthesized
   ptr-abstract-declarator if any, in order */
template <typename Out>
void abstract_declarator_suffixes(NoptrAbstractDeclarator d, Out *out)
{
    uint32_t first = 0;
    if (abstract_parenthesized(d))
        first = 3;
    /* [dcl.decl]/5: a noptr-abstract-pack-declarator, ...[N] */
    else if (d[0].is(PreprocessingOpOrPunc::Ellipsis))
        first = 1;
    declarator_suffixes_from(d, first, out);
}

/*
 * [dcl.pre]/1:
 *
 *     decl-specifier-seq:
 *         decl-specifier attribute-specifier-seq_opt
 *         decl-specifier decl-specifier-seq
 *
 * its decl-specifiers in order (a token for a keyword one)
 */
inline SyntaxElements decl_specifiers(SyntaxRef seq)
{
    return seq.elements();
}
/* [class.pre]/1: class-head-name: nested-name-specifier class-name (an
   identifier, or a template-id) */
struct QualifiedClassHeadName {
    NestedNameSpecifier nested_name_specifier;
    SyntaxElement class_name;
};
inline QualifiedClassHeadName qualified_class_head_name(ClassHeadName written)
{
    QualifiedClassHeadName parts;
    for (SyntaxElement element : SyntaxRef(written).elements()) {
        if (!element.is_token() && NestedNameSpecifier::accepts(element.kind()))
            parts.nested_name_specifier = NestedNameSpecifier(element);
        else
            parts.class_name = element;
    }
    return parts;
}

/* [class.pre]/1, [dcl.type.elab]: whether the class a class-specifier or an
   elaborated-type-specifier names is written with a nested-name-specifier */
inline bool names_class_qualified(SyntaxElement specifier)
{
    if (ClassSpecifier::accepts(specifier.kind()))
        specifier = ClassSpecifier(specifier).class_head();
    bool found = false;
    for (SyntaxElement e : specifier.elements()) {
        if (e.is_token())
            continue;
        found =
            found || NestedNameSpecifier::accepts(e.kind()) ||
            (ClassHeadName::accepts(e.kind()) &&
             qualified_class_head_name(ClassHeadName(e)).nested_name_specifier);
    }
    return found;
}

/* [dcl.spec]: `friend` among them */
inline bool has_friend_specifier(DeclSpecifierSeq seq)
{
    bool found = false;
    for (SyntaxElement specifier : decl_specifiers(seq))
        found = found || (specifier.is_token() &&
                          specifier.keyword() == StandardKeyword::Friend);
    return found;
}

/* [lex.string]/9: the string-literal tokens concatenated into one */
/* [ext:clang_pack_indexing]: "identifier ... [ constant-expression ]", of a
   specifier or an expression: its identifier and its index */
struct PackIndexWords {
    SyntaxElement identifier, index;
};
inline PackIndexWords pack_index_words(SyntaxElement written)
{
    PackIndexWords words;
    uint32_t at = 0;
    for (SyntaxElement e : written.elements()) {
        if (at == 0)
            words.identifier = e;
        else if (at == 3)
            words.index = e;
        at++;
    }
    return words;
}

inline SyntaxElements string_literal_pieces(SyntaxElement literal)
{
    return literal.elements();
}

/*
 * [expr.unary]/1:
 *
 *     unary-expression:
 *         unary-operator cast-expression
 *
 * its unary-operator and its operand
 */
inline SyntaxElement unary_operator(UnaryOperation written)
{
    return written[0];
}
inline SyntaxElement unary_operand(UnaryOperation written)
{
    return written[1];
}

/*
 * [temp.param]/1:
 *
 *     type-parameter:
 *         type-parameter-key ..._opt identifier_opt
 *         type-parameter-key identifier_opt = type-id
 *
 * its identifier, whether it is a pack, and its default type-id
 */
struct TypeParameterParts {
    SyntaxElement identifier;
    bool pack = false;
    SyntaxElement default_argument;
};
inline TypeParameterParts type_parameter_parts(TypeParameter written)
{
    TypeParameterParts parts;
    bool equal = false;
    for (SyntaxElement e : written.elements()) {
        if (equal) {
            parts.default_argument = e;
            break;
        }
        if (e.is(PreprocessingOpOrPunc::Ellipsis))
            parts.pack = true;
        else if (e.is(PreprocessingOpOrPunc::Equal))
            equal = true;
        else if (e.is_identifier())
            parts.identifier = e;
    }
    return parts;
}

/* [ext:gnu_typeof]: the operand of typeof ( operand ), or of typeof before
   a unary-expression */
inline SyntaxElement typeof_operand(SyntaxElement written)
{
    SyntaxElement operand = SyntaxRef(written)[1];
    if (operand.is(PreprocessingOpOrPunc::LeftParenthesis))
        return SyntaxRef(written)[2];
    return operand;
}

/* [dcl.type.decltype]: decltype ( expression ): the operand, a token when
   it is a literal or keyword alone */
inline SyntaxElement decltype_operand(DecltypeSpecifier written)
{
    if (SyntaxElement name = written.identifier())
        return name;
    if (SyntaxElement node = written.expression())
        return node;
    bool open = false;
    for (SyntaxElement element : written.elements()) {
        if (open)
            return element;
        open = element.is(PreprocessingOpOrPunc::LeftParenthesis);
    }
    return {};
}

/*
 * [ext:clang_type_traits]: a clang-type-trait-argument is a type-id,
 * written alone or as the first element of a node (a type-id followed by
 * what the parse keeps with it); its type-id, none for an expression
 */
inline SyntaxElement trait_argument_type_id(SyntaxElement argument)
{
    if (argument.is_token())
        return {};
    if (argument.kind() == SyntaxKind::TypeId)
        return argument;
    SyntaxElement first = *argument.elements().begin();
    if (first.is_token() || first.kind() != SyntaxKind::TypeId)
        return {};
    return first;
}

/*
 * [dcl.enum]/1:
 *
 *     enum-head:
 *         enum-key attribute-specifier-seq_opt enum-head-name_opt enum-base_opt
 *     opaque-enum-declaration:
 *         enum-key attribute-specifier-seq_opt enum-head-name enum-base_opt ;
 *
 * the parts of an enum-specifier's or opaque-enum-declaration's head,
 * whether the parse made an enum-head node of them or left them in the
 * declaration (`enum {` keeps its keyword alone)
 */
struct EnumHeadParts {
    /* enum class or enum struct (an enum-key node; `enum` alone is a
       token) */
    bool scoped = false;
    SyntaxElement key;
    /* the identifier, or an enum-head-name of a nested-name-specifier */
    SyntaxElement name;
    bool qualified = false;
    SyntaxElement attributes;
    SyntaxElement base;
};
inline void enum_head_part(SyntaxElement e, EnumHeadParts *parts)
{
    if (e.is_token()) {
        if (e.keyword() == StandardKeyword::Enum)
            parts->key = e;
        else if (e.is_identifier())
            parts->name = e;
        return;
    }
    switch (e.kind()) {
    case SyntaxKind::EnumHead:
        for (SyntaxElement part : e.elements()) {
            if (part.is(PreprocessingOpOrPunc::LeftBrace))
                return;
            enum_head_part(part, parts);
        }
        return;
    case SyntaxKind::EnumKey:
        parts->scoped = true;
        parts->key = e;
        return;
    case SyntaxKind::EnumHeadName:
        parts->name = e;
        parts->qualified = true;
        return;
    case SyntaxKind::EnumBase:
        parts->base = e;
        return;
    default:
        parts->attributes = e;
        return;
    }
}
inline EnumHeadParts enum_head_parts(SyntaxRef written);
/* the tokens `written` is made of, in order */
inline void tokens_of(SyntaxElement written, ScratchFrame<SyntaxElement> *out)
{
    if (written.is_token()) {
        out->append(written);
        return;
    }
    for (TokenIndex t = written.first_token(); t < written.end_token(); t++)
        out->append(SyntaxElement::from_token(t));
}
/* [temp.names]/5: whether the keyword `template` is the token before the
   name `written` */
inline bool follows_template_keyword(SyntaxElement written)
{
    TokenIndex first = SyntaxRef(written).first_token();
    if (written.is_token())
        first = written.token();
    return first.index() > 0 &&
           SyntaxElement::from_token(first - 1).is(StandardKeyword::Template);
}
/* the class-specifier or enum-specifier among the specifiers `written`, or
   of the type-id it is (none: it defines no type) */
inline SyntaxElement type_definition(SyntaxElement written)
{
    for (SyntaxElement specifier : written.elements()) {
        if (!specifier.is_node())
            continue;
        if (ClassSpecifier::accepts(specifier.kind()) ||
            EnumSpecifier::accepts(specifier.kind()))
            return specifier;
        if (specifier.is(SyntaxKind::TypeSpecifierSeq,
                         SyntaxKind::DefiningTypeSpecifierSeq))
            return type_definition(specifier);
    }
    return {};
}
/* ... its name, an identifier, a template-id or a qualified name (none: it
   is unnamed) */
inline SyntaxElement defined_type_name(SyntaxElement definition)
{
    if (ClassSpecifier::accepts(definition.kind())) {
        ClassHead head = ClassSpecifier(definition).class_head();
        if (SyntaxElement qualified = head.class_head_name())
            return qualified;
        SyntaxElement name;
        for (SyntaxElement word : SyntaxRef(head).elements())
            if (!name && word.is_identifier())
                name = word;
        return name;
    }
    return enum_head_parts(SyntaxRef(definition)).name;
}
inline EnumHeadParts enum_head_parts(SyntaxRef written)
{
    EnumHeadParts parts;
    for (SyntaxElement e : written.elements()) {
        if (e.is(PreprocessingOpOrPunc::LeftBrace))
            break;
        enum_head_part(e, &parts);
    }
    return parts;
}

/*
 * [dcl.type.elab]/1:
 *
 *     elaborated-enum-specifier:
 *         enum nested-name-specifier_opt identifier
 *
 * its nested-name-specifier and identifier, whether the parse kept them in
 * the node or in an enum-head-name of them (a declaration's decl-specifier;
 * no identifier: a simple-template-id's)
 */
struct ElaboratedEnumParts {
    NestedNameSpecifier nested;
    SyntaxElement identifier;
};
inline ElaboratedEnumParts
elaborated_enum_parts(ElaboratedEnumSpecifier written)
{
    for (SyntaxElement e : written.elements())
        if (!e.is_token() && e.kind() == SyntaxKind::EnumHeadName) {
            EnumHeadName name(e);
            return {.nested = name.nested_name_specifier(),
                    .identifier = name.identifier()};
        }
    return {.nested = written.nested_name_specifier(),
            .identifier = written.identifier()};
}

/* the nested-name-specifier of the class or the enumeration that
   `specifier`, or an opaque-enum-declaration, declares (none: unqualified) */
inline NestedNameSpecifier declared_type_qualifier(SyntaxElement specifier)
{
    if (ClassSpecifier::accepts(specifier.kind()))
        specifier = ClassSpecifier(specifier).class_head();
    for (SyntaxElement e : specifier.elements()) {
        if (e.is_token())
            continue;
        if (NestedNameSpecifier::accepts(e.kind()))
            return {e};
        if (ClassHeadName::accepts(e.kind()))
            return qualified_class_head_name(ClassHeadName(e))
                .nested_name_specifier;
        if (e.kind() == SyntaxKind::EnumHead ||
            e.kind() == SyntaxKind::EnumHeadName)
            return declared_type_qualifier(e);
    }
    return {};
}

/* [ext:clang_later_edition_features] CWG2363: the class or struct after its
   `enum` */
inline SyntaxElement enum_class_key(ElaboratedEnumSpecifier written)
{
    for (SyntaxElement e : written.elements())
        if (!e.is_token() && e.kind() == SyntaxKind::EnumKey)
            for (SyntaxElement key : e.elements())
                if (!key.is(StandardKeyword::Enum))
                    return key;
    return {};
}

/* [enum.udecl]/1, as CWG2621 amends it: the simple-template-id an
   elaborated-enum-specifier names its enumeration by */
inline Optional<SimpleTemplateId>
enum_template_id(ElaboratedEnumSpecifier written)
{
    for (SyntaxElement e : written.elements())
        if (!e.is_token() && e.kind() == SyntaxKind::SimpleTemplateId)
            return SimpleTemplateId(e);
    return none_value;
}

/* a decl-specifier-seq's enum-specifier, if it has one */
inline Optional<EnumSpecifier> enum_specifier_of(SyntaxElement specifiers)
{
    if (!specifiers)
        return none_value;
    if (EnumSpecifier::accepts(specifiers.kind()))
        return EnumSpecifier(specifiers);
    for (SyntaxElement e : specifiers.elements())
        if (!e.is_token() && EnumSpecifier::accepts(e.kind()))
            return EnumSpecifier(e);
    return none_value;
}

/*
 * [dcl.enum]/1:
 *
 *     enumerator-list:
 *         enumerator-definition
 *         enumerator-list , enumerator-definition
 *
 * an enum-specifier's enumerator-definitions in order, without the commas:
 * an identifier token, or an enumerator-definition node
 */
template <typename Out> void enumerator_definitions(SyntaxRef written, Out *out)
{
    bool braced = false;
    for (SyntaxElement e : written.elements()) {
        if (!braced) {
            braced = e.is(PreprocessingOpOrPunc::LeftBrace);
            continue;
        }
        if (e.is(PreprocessingOpOrPunc::Comma) ||
            e.is(PreprocessingOpOrPunc::RightBrace))
            continue;
        if (!e.is_token() && e.kind() == SyntaxKind::EnumeratorList) {
            list_items(e, out);
            continue;
        }
        out->append(e);
    }
}

/*
 * [expr.prim.id.qual]/1:
 *
 *     nested-name-specifier:
 *         ::
 *         type-name ::
 *         namespace-name ::
 *         nested-name-specifier identifier ::
 *         ...
 *
 * its identifiers, simple-template-ids and decltype-specifier in order (the
 * `template` of a `template` X<T>:: is not one); whether it begins with the
 * global ::, and whether it is made of them alone
 */
struct NestedNameParts {
    bool global = false;
    bool plain = true;
};
template <typename Out>
void nested_name_component(SyntaxElement e, NestedNameParts *parts, bool *first,
                           Out *out)
{
    if (e.is(PreprocessingOpOrPunc::ColonColon)) {
        if (*first)
            parts->global = true;
        *first = false;
        return;
    }
    if (!e.is_token() && e.kind() == SyntaxKind::NestedNameSpecifier) {
        for (SyntaxElement part : e.elements())
            nested_name_component(part, parts, first, out);
        return;
    }
    *first = false;
    if (e.is(StandardKeyword::Template))
        return;
    /* (a simple-template-id is a component of its own: its template-name
       and arguments) */
    if (e.is_identifier() ||
        (!e.is_token() && (e.kind() == SyntaxKind::SimpleTemplateId ||
                           DecltypeSpecifier::accepts(e.kind())))) {
        out->append(e);
        return;
    }
    parts->plain = false;
}
template <typename Out>
NestedNameParts nested_name_components(SyntaxRef written, Out *out)
{
    NestedNameParts parts;
    bool first = true;
    for (SyntaxElement e : written.elements())
        nested_name_component(e, &parts, &first, out);
    return parts;
}

/* [dcl.meaning]/1: the nested-name-specifier's first component is a
   decltype-specifier */
inline bool begins_with_decltype(SyntaxElement written)
{
    while (written && !written.is_token()) {
        if (DecltypeSpecifier::accepts(written.kind()))
            return true;
        if (written.kind() != SyntaxKind::NestedNameSpecifier)
            return false;
        SyntaxElement first;
        for (SyntaxElement e : written.elements())
            if (!first)
                first = e;
        written = first;
    }
    return false;
}

/* [temp.names]/5: whether the keyword `template` is written before the
   part `name` of a qualified-id or nested-name-specifier (`previous`: what
   the walk saw last) */
inline bool template_keyword_before(SyntaxElement written, SyntaxElement name,
                                    bool *previous)
{
    for (SyntaxElement e : written.elements()) {
        if (!e.is_token() && e.kind() == SyntaxKind::NestedNameSpecifier) {
            if (template_keyword_before(e, name, previous))
                return true;
            continue;
        }
        if (SyntaxChild(e).bits == SyntaxChild(name).bits)
            return *previous;
        *previous = e.is(StandardKeyword::Template);
    }
    return false;
}
inline bool template_keyword_before(SyntaxElement written, SyntaxElement name)
{
    bool previous = false;
    return template_keyword_before(written, name, &previous);
}

/* the < and the > of a template-id, for its reading as two comparisons */
struct AngleBrackets {
    SyntaxElement less, greater;
};
inline AngleBrackets angle_brackets(SyntaxElement template_id)
{
    AngleBrackets made;
    for (SyntaxElement e : SyntaxRef(template_id).elements()) {
        if (e.is(PreprocessingOpOrPunc::Less))
            made.less = e;
        else if (e.is(PreprocessingOpOrPunc::Greater))
            made.greater = e;
    }
    return made;
}

/* the one decl-specifier of the sequence (none: it has several) */
inline SyntaxElement sole_specifier(DeclSpecifierSeq seq)
{
    SyntaxElement sole;
    for (SyntaxElement specifier : SyntaxRef(seq).elements()) {
        if (sole)
            return {};
        sole = specifier;
    }
    return sole;
}

/* [ext:clang_objective_c] the name of the class, after '@' and 'interface',
   an identifier too */
inline SyntaxElement objective_c_class_name(ClangObjectiveCInterface interface_)
{
    return SyntaxRef(interface_)[2];
}

} // namespace cplusplus::sema::syntax
