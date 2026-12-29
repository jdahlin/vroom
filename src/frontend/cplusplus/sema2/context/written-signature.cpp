/*
 * written-signature.cpp: [ext:clang_predefined_names] the types of a
 * function's declaration as it writes them, which clang prints in
 * __PRETTY_FUNCTION__ and the model does not keep: typedef-names, a class
 * template's injected-class-name as "C<T>", const and volatile first, an
 * array parameter as a pointer, no parameter name or default argument.
 * Read from the declaration's syntax.  An unusual declarator is not
 * followed.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

/* the text of the token at `t` */
static void spelled(Context &context, TokenIndex t, OwnedBuffer &out)
{
    out.get()->n = 0;
    context.spelling(SyntaxElement::from_token(t), out.get());
}

/* a node's children in a list, for a walk that looks behind or ahead */
static void listed_elements(SyntaxElement node, OwnedArray<SyntaxElement> &out)
{
    for (SyntaxElement part : node.elements())
        out.append(part);
}

static bool token_is(Context &context, TokenIndex t, const char *text)
{
    return context.spells(SyntaxElement::from_token(t), text);
}

static bool word_character(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

/* the first token of an element */
static TokenIndex first_of(SyntaxElement e)
{
    if (e.is_token())
        return e.token();
    return e.first_token();
}

/* clang's spacing of a printed type: a piece joins the text so far with a
   space between words, before a * or & that follows a word or a closing >,
   and after a comma */
static void join(DiagnosticText &out, const char *text, size_t length)
{
    if (!length)
        return;
    if (!out.empty()) {
        char p = out.last();
        char q = text[0];
        bool pw = word_character(p);
        bool qw = word_character(q);
        bool space = (pw && qw) ||
                     ((pw || p == '>') && (q == '*' || q == '&')) || p == ',' ||
                     (p == '>' && qw);
        if (space)
            out.append(" ");
    }
    out.append(text, length);
}

static void join_token(Context &context, TokenIndex t, DiagnosticText &out)
{
    OwnedBuffer word;
    spelled(context, t, word);
    join(out, word.data(), word.size());
}

/* the tokens of element e, joined */
static void join_element(Context &context, SyntaxElement e, DiagnosticText &out)
{
    if (e.is_token()) {
        join_token(context, e.token(), out);
        return;
    }
    for (TokenIndex t = e.first_token(); t < e.end_token(); t++)
        join_token(context, t, out);
}

/* [impl.clang] a template-parameter without a name, by its place:
   "type-parameter-0-1" */
static void append_place(DiagnosticText &out, const TemplateParameter &of)
{
    switch (of.kind) {
    case TemplateParameterKind::Type:
        out.append("type");
        break;
    case TemplateParameterKind::NonType:
        out.append("value");
        break;
    case TemplateParameterKind::Template:
        out.append("template");
        break;
    }
    out.append("-parameter-");
    out.append_integer(of.position.depth, false);
    out.append("-");
    out.append_integer(of.position.index, false);
}

/* whether the place `at` is in the declaration of the translation unit's
   sequence that is being analysed: the syntax before it was given back */
static bool in_analysed_declaration(Context &context, Location at)
{
    SyntaxElement whole = context.analysed_declaration;
    return whole.is_node() &&
           !SourceReader::precedes(at, context.location(whole)) &&
           SourceReader::precedes(at, context.location_after(whole));
}

/* the last child of `node` that begins no later than the place `at`, and
   is no empty node; the children are in the order of their places, and a
   namespace or a class has many */
static SyntaxElement child_at(Context &context, SyntaxElement node, Location at)
{
    SyntaxElements children = node.elements();
    uint32_t low = 0;
    uint32_t high = children.size();
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        if (SourceReader::precedes(at, context.location(children[middle])))
            high = middle;
        else
            low = middle + 1;
    }
    while (low > 0) {
        SyntaxElement c = children[low - 1];
        if (!c.is_node() || c.first_token() != c.end_token())
            return c;
        low--;
    }
    return {};
}

/* the simple-template-id whose name is at `at` */
static Optional<SyntaxElement> template_id_at(Context &context, Location at)
{
    if (auto kept = context.kept_declaration(at)) {
        if (!*kept)
            return none_value;
        return kept;
    }
    if (!in_analysed_declaration(context, at))
        return none_value;
    SyntaxElement node = context.analysed_declaration;
    while (node && node.is_node()) {
        if (node.is(SyntaxKind::SimpleTemplateId) &&
            context.location(node) == at)
            return node;
        node = child_at(context, node, at);
    }
    return none_value;
}

static bool is_binary(SyntaxElement e)
{
    return e.is(SyntaxKind::MultiplicativeExpression) ||
           e.is(SyntaxKind::AdditiveExpression) ||
           e.is(SyntaxKind::ShiftExpression) ||
           e.is(SyntaxKind::CompareExpression) ||
           e.is(SyntaxKind::RelationalExpression) ||
           e.is(SyntaxKind::EqualityExpression) ||
           e.is(SyntaxKind::AndExpression) ||
           e.is(SyntaxKind::ExclusiveOrExpression) ||
           e.is(SyntaxKind::InclusiveOrExpression) ||
           e.is(SyntaxKind::LogicalAndExpression) ||
           e.is(SyntaxKind::LogicalOrExpression) ||
           e.is(SyntaxKind::ConditionalExpression);
}

/* [impl.clang] a template-argument as it is written: a space around a binary
   operator and before a declarator's parenthesis */
static void append_written(Context &context, SyntaxElement e,
                           DiagnosticText &out)
{
    if (e.is_token()) {
        join_token(context, e.token(), out);
        return;
    }
    if ((e.is(SyntaxKind::AbstractDeclarator) ||
         e.is(SyntaxKind::PtrAbstractDeclarator) ||
         e.is(SyntaxKind::NoptrAbstractDeclarator) ||
         e.is(SyntaxKind::ParametersAndQualifiers)) &&
        token_is(context, e.first_token(), "(") && !out.empty() &&
        (word_character(out.last()) || out.last() == '>'))
        out.append(" ");
    bool binary = is_binary(e);
    bool first = true;
    for (SyntaxElement c : e.elements()) {
        if (binary && !first && out.last() != ' ')
            out.append(" ");
        /* ([temp.names]/3: a >> ends two lists, each of which has it) */
        if (e.is(SyntaxKind::SimpleTemplateId) && c.is_token() &&
            token_is(context, c.token(), ">>"))
            join(out, ">", 1);
        else
            append_written(context, c, out);
        first = false;
    }
}

/* "<T, U...>" of the class template whose specialization `injected` is */
static void append_injected_arguments(Context &context, Class injected,
                                      DiagnosticText &out)
{
    /* (a specialization's own template-id, whose name is there) */
    Class written = injected.instantiation_pattern().value_or(injected);
    if (auto id = template_id_at(context, written.where())) {
        DiagnosticText whole;
        append_written(context, *id, whole);
        if (const char *arguments = strchr(whole.text(), '<'))
            out.append(arguments);
        return;
    }
    Template of = injected.specialization()->of();
    out.append("<");
    for (uint32_t k = 0; k < of.parameter_count(); k++) {
        if (k)
            out.append(", ");
        TemplateParameter parameter = of.parameter(k);
        if (parameter.name)
            context.append_name(out, *parameter.name);
        else
            append_place(out, parameter);
        if (parameter.pack)
            out.append("...");
    }
    out.append(">");
}

/* a decl-specifier-seq as a type: the specifiers that are no type's left
   out, const and volatile first; false for one not followed */
static bool written_base(Context &context, SyntaxElement seq,
                         Optional<Class> injected, DiagnosticText &out)
{
    static constexpr auto dropped = std::to_array<const char *>({
        "static",
        "inline",
        "constexpr",
        "consteval",
        "constinit",
        "virtual",
        "explicit",
        "friend",
        "extern",
        "mutable",
        "register",
        "thread_local",
        "__inline",
        "__inline__",
        "__extension__",
        "typedef",
    });
    bool is_const = false;
    bool is_volatile = false;
    DiagnosticText text;
    OwnedArray<SyntaxElement> specifiers;
    listed_elements(seq, specifiers);
    for (uint32_t i = 0; i < specifiers.size(); i++) {
        SyntaxElement c = specifiers[i];
        TokenIndex first = first_of(c);
        if (token_is(context, first, "__attribute__") ||
            token_is(context, first, "[") || token_is(context, first, "[[") ||
            token_is(context, first, "alignas") ||
            token_is(context, first, "__declspec") ||
            token_is(context, first, "explicit"))
            continue;
        if (!c.is_token()) {
            join_element(context, c, text);
            continue;
        }
        bool drop = false;
        for (const char *d : dropped)
            drop = drop || token_is(context, first, d);
        if (drop)
            continue;
        if (token_is(context, first, "const")) {
            is_const = true;
            continue;
        }
        if (token_is(context, first, "volatile")) {
            is_volatile = true;
            continue;
        }
        join_token(context, first, text);
        /* C alone in a member of C<T>, or of a class in it: C<T> */
        Optional<Class> named;
        if (c.is_identifier())
            named = injected;
        while (named &&
               !(named->specialization() && context.name(c) == named->name())) {
            auto owner = named->scope().owner();
            named = none_value;
            if (owner)
                named = owner->as_class();
        }
        if (!named)
            continue;
        if (i + 1 < specifiers.size() && specifiers[i + 1].is_token() &&
            token_is(context, specifiers[i + 1].token(), "<"))
            continue;
        append_injected_arguments(context, *named, text);
    }
    if (text.empty())
        return false;
    if (is_const)
        out.append("const ");
    if (is_volatile)
        out.append("volatile ");
    out.append(text);
    return true;
}

static bool written_parameters(Context &context, SyntaxElement list,
                               Optional<Class> injected, DiagnosticText &out);

/* what a parameter's declarator has besides the text written of it */
struct WrittenShape {
    /* more of the declarator follows its outermost part */
    bool followed = false;
    /* the ellipsis of a function parameter pack, which clang prints after
       the whole type: T (&)[3]... */
    bool pack = false;
};

/* a noptr-declarator or a noptr-abstract-declarator */
static bool is_noptr(SyntaxElement d)
{
    return d.is(SyntaxKind::NoptrDeclarator) ||
           d.is(SyntaxKind::NoptrAbstractDeclarator);
}

/* the declarator of a parameter (or a return type's ptr-operators), its
   name left out.  `top`: `d` holds the declarator's outermost part, the
   one next to its name, an array or a function of which is adjusted to a
   pointer ([dcl.fct]/5) */
static bool written_declarator(Context &context, SyntaxElement d,
                               Optional<Class> injected, DiagnosticText &out,
                               bool top, WrittenShape &shape)
{
    if (d.is_token()) {
        if (d.is_identifier())
            return true;
        if (token_is(context, d.token(), "..."))
            shape.pack = true;
        else
            join_token(context, d.token(), out);
        return true;
    }
    if (d.is(SyntaxKind::PtrOperator)) {
        join_element(context, d, out);
        return true;
    }
    if (d.is(SyntaxKind::ParametersAndQualifiers)) {
        if (top)
            out.append("(*)");
        DiagnosticText list;
        if (!written_parameters(context, d, injected, list))
            return false;
        out.append("(");
        out.append(list);
        out.append(")");
        return true;
    }
    if (d.is(SyntaxKind::QualifiedId))
        return true;
    bool brackets = false;
    /* (a group, (&a)[3]: the brackets after it are the type's, not the
       parameter's array) */
    bool grouped = false;
    for (SyntaxElement part : d.elements())
        if (part.is_token() && token_is(context, part.token(), "("))
            grouped = true;
    OwnedArray<SyntaxElement> parts;
    listed_elements(d, parts);
    /* (the next part of this noptr-declarator is next to the name) */
    bool outermost = top && is_noptr(d) && !grouped;
    for (uint32_t i = 0; i < parts.size(); i++) {
        SyntaxElement c = parts[i];
        if (c.is_token() && token_is(context, c.token(), "[")) {
            if (outermost) {
                outermost = false;
                /* the bound is dropped with the adjustment */
                while (i < parts.size() &&
                       !(parts[i].is_token() &&
                         token_is(context, parts[i].token(), "]")))
                    i++;
                if (shape.followed || i + 1 < parts.size())
                    out.append("(*)");
                else
                    join(out, "*", 1);
                continue;
            }
            brackets = true;
            join(out, "[", 1);
            continue;
        }
        if (c.is_token() && token_is(context, c.token(), "]")) {
            brackets = false;
            join(out, "]", 1);
            continue;
        }
        if (brackets) {
            join_element(context, c, out);
            continue;
        }
        if (c.is_token() && token_is(context, c.token(), "(")) {
            out.append("(");
            continue;
        }
        if (c.is_token() && token_is(context, c.token(), ")")) {
            out.append(")");
            continue;
        }
        /* (what follows a group, or an inner noptr-declarator, is not the
           outermost part) */
        bool inner_top = top && !c.is(SyntaxKind::PtrOperator);
        if (c.is(SyntaxKind::ParametersAndQualifiers))
            inner_top = outermost;
        if (is_noptr(c)) {
            outermost = false;
            shape.followed = !grouped && i + 1 < parts.size();
        }
        if (!written_declarator(context, c, injected, out, inner_top, shape))
            return false;
        shape.followed = false;
    }
    return true;
}

/* one parameter-declaration as clang prints its type */
static bool written_parameter(Context &context, SyntaxElement p,
                              Optional<Class> injected, DiagnosticText &out)
{
    SyntaxElement seq;
    SyntaxElement declarator;
    for (SyntaxElement c : p.elements()) {
        if (c.is(SyntaxKind::DeclSpecifierSeq)) {
            seq = c;
            continue;
        }
        if (c.is_token() && token_is(context, c.token(), "="))
            break;
        if (!declarator)
            declarator = c;
    }
    if (!seq)
        return false;
    DiagnosticText base;
    if (!written_base(context, seq, injected, base))
        return false;
    DiagnosticText d;
    WrittenShape shape;
    if (declarator &&
        !written_declarator(context, declarator, injected, d, true, shape))
        return false;
    out.append(base);
    if (!d.empty()) {
        out.append(" ");
        out.append(d);
    }
    if (shape.pack)
        out.append("...");
    return true;
}

/* the type-id of a trailing-return-type, false for one whose declarator
   surrounds its name */
static bool written_type_id(Context &context, SyntaxElement trailing,
                            Optional<Class> injected, DiagnosticText &out)
{
    SyntaxElement id;
    for (SyntaxElement c : trailing.elements())
        id = c;
    SyntaxElement declarator;
    if (id.is(SyntaxKind::TypeId)) {
        SyntaxElement seq;
        for (SyntaxElement c : id.elements())
            if (!seq)
                seq = c;
            else
                declarator = c;
        id = seq;
    }
    if (!written_base(context, id, injected, out))
        return false;
    if (!declarator)
        return true;
    DiagnosticText d;
    join_element(context, declarator, d);
    if (d.first() != '*' && d.first() != '&')
        return false;
    out.append(" ");
    out.append(d);
    return true;
}

/* the parameter types of a parameters-and-qualifiers (or lambda-declarator)
   list */
static bool written_parameters(Context &context, SyntaxElement list,
                               Optional<Class> injected, DiagnosticText &out)
{
    /* (a ... right after a parameter-declaration expands it, R...; one
       after a comma, or alone, is the ellipsis) */
    bool after_parameter = false;
    for (SyntaxElement c : list.elements()) {
        if (c.is_token()) {
            if (token_is(context, c.token(), "...")) {
                TokenIndex before = c.token();
                before--;
                if (!after_parameter &&
                    !(!out.empty() && !token_is(context, before, ",")) &&
                    !out.empty())
                    out.append(", ");
                out.append("...");
            }
            after_parameter = false;
            continue;
        }
        after_parameter = c.is(SyntaxKind::ParameterDeclaration);
        if (c.is(SyntaxKind::ParameterDeclarationClause) ||
            c.is(SyntaxKind::ParameterDeclarationList)) {
            DiagnosticText inner;
            if (!written_parameters(context, c, injected, inner))
                return false;
            if (!inner.empty()) {
                if (!out.empty())
                    out.append(", ");
                out.append(inner);
            }
            continue;
        }
        if (c.is(SyntaxKind::ParameterDeclaration)) {
            if (!out.empty())
                out.append(", ");
            if (!written_parameter(context, c, injected, out))
                return false;
        }
    }
    /* (void): no parameter */
    if (out.size() == 4 && !memcmp(out.text(), "void", 4))
        out.clear();
    return true;
}

/* the innermost declaration or lambda-expression around the place `at`:
   one a template kept, or one of the declaration being analysed */
static Optional<SyntaxElement> found_declaration(Context &context, Location at);

static Optional<SyntaxElement> declaration_at(Context &context, Location at)
{
    if (auto kept = context.kept_declaration(at)) {
        if (!*kept)
            return none_value;
        return kept;
    }
    return found_declaration(context, at);
}

/* ... in the declaration being analysed */
static Optional<SyntaxElement> found_declaration(Context &context, Location at)
{
    if (!in_analysed_declaration(context, at))
        return none_value;
    SyntaxElement node = context.analysed_declaration;
    Optional<SyntaxElement> found;
    while (node.is_node()) {
        if (node.is(SyntaxKind::FunctionDefinition) ||
            node.is(SyntaxKind::SimpleDeclaration) ||
            node.is(SyntaxKind::MemberDeclaration) ||
            node.is(SyntaxKind::LambdaExpression))
            found = node;
        SyntaxElement next = child_at(context, node, at);
        if (!next)
            break;
        node = next;
    }
    return found;
}

static bool is_conversion(Function f)
{
    auto owner = f.member_of();
    return owner && !owner->is_closure() && !f.is_constructor() &&
           !f.name().is_identifier() && !f.name().is_operator() &&
           !f.name().is_destructor();
}

/* the syntax of a declaration: its decl-specifier-seq, the ptr-operators
   before its name and its parameters-and-qualifiers */
struct DeclaredSyntax {
    SyntaxElement seq;
    DiagnosticText operators;
    SyntaxElement parameters;
    SyntaxElement trailing;
};

/* [class.conv.fct]/1: the type a conversion function's name writes, its
   conversion-type-id's specifiers and ptr-operators, which stand where a
   declaration's decl-specifier-seq and ptr-operators do */
static void conversion_type_syntax(Context &context, SyntaxElement declarator,
                                   DeclaredSyntax &out)
{
    OwnedArray<SyntaxElement> pending;
    pending.append(declarator);
    for (uint32_t i = 0; i < pending.size(); i++) {
        SyntaxElement n = pending[i];
        bool named = n.is(SyntaxKind::ConversionFunctionId) ||
                     n.is(SyntaxKind::ConversionTypeId) ||
                     n.is(SyntaxKind::ConversionDeclarator);
        for (SyntaxElement c : n.elements()) {
            if (!c.is_node() || c.is(SyntaxKind::ParametersAndQualifiers))
                continue;
            /* (clang prints what a decltype denotes) */
            if (named && c.is(SyntaxKind::TypeSpecifierSeq) &&
                !token_is(context, c.first_token(), "decltype"))
                out.seq = c;
            else if (named && c.is(SyntaxKind::PtrOperator))
                join_element(context, c, out.operators);
            else
                pending.append(c);
        }
    }
}

static bool declared_syntax(Context &context, Function f, DeclaredSyntax &out)
{
    auto owner = f.member_of();
    /* a lambda's call operator, or its specialization: the lambda's */
    bool lambda = owner && owner->is_closure();
    Optional<SyntaxElement> found;
    if (lambda) {
        found = declaration_at(context, owner->where());
    } else if (auto kept = context.kept_declaration_of(f)) {
        /* (a class template's member was kept as its class declares it, a
           template's specialization has the declaration it was made from:
           what clang prints of each) */
        if (*kept)
            found = kept;
    } else if (auto body = context.open_definition(f)) {
        /* (a function whose body is being analysed: that definition's
           declarator, as clang prints it, and not an earlier
           declaration's) */
        found = found_declaration(context, *body);
    } else {
        found = found_declaration(context, f.where());
    }
    if (!found)
        return false;
    SyntaxElement n = *found;
    if (lambda) {
        if (!n.is(SyntaxKind::LambdaExpression))
            return false;
        for (SyntaxElement d : n.elements())
            if (d.is(SyntaxKind::LambdaDeclarator)) {
                for (SyntaxElement part : d.elements())
                    if (part.is(SyntaxKind::TrailingReturnType))
                        out.trailing = part;
                out.parameters = d;
            }
        return true;
    }
    SyntaxElement declarator;
    for (SyntaxElement c : n.elements()) {
        if (c.is(SyntaxKind::DeclSpecifierSeq))
            out.seq = c;
        else if (c.is(SyntaxKind::PtrDeclarator) ||
                 c.is(SyntaxKind::NoptrDeclarator) ||
                 c.is(SyntaxKind::Declarator))
            declarator = c;
        else if ((c.is(SyntaxKind::MemberDeclaratorList) ||
                  c.is(SyntaxKind::MemberDeclarator) ||
                  c.is(SyntaxKind::InitDeclaratorList) ||
                  c.is(SyntaxKind::InitDeclarator)) &&
                 !declarator) {
            SyntaxElement d = c;
            while (d.is_node() && (d.is(SyntaxKind::MemberDeclaratorList) ||
                                   d.is(SyntaxKind::MemberDeclarator) ||
                                   d.is(SyntaxKind::InitDeclaratorList) ||
                                   d.is(SyntaxKind::InitDeclarator))) {
                auto begin = d.elements().begin();
                if (!(begin != d.elements().end()))
                    break;
                d = *begin;
            }
            declarator = d;
        }
    }
    if (!declarator)
        return false;
    /* noptr-declarator parameters-and-qualifiers trailing-return-type */
    if (declarator.is(SyntaxKind::Declarator)) {
        SyntaxElement inner;
        for (SyntaxElement part : declarator.elements()) {
            if (part.is(SyntaxKind::TrailingReturnType))
                out.trailing = part;
            else if (part.is(SyntaxKind::PtrDeclarator) ||
                     part.is(SyntaxKind::NoptrDeclarator))
                inner = part;
        }
        if (!inner)
            return false;
        declarator = inner;
    }
    while (declarator.is(SyntaxKind::PtrDeclarator)) {
        OwnedArray<SyntaxElement> parts;
        for (SyntaxElement part : declarator.elements())
            parts.append(part);
        for (uint32_t i = 0; i + 1 < parts.size(); i++) {
            if (!parts[i].is(SyntaxKind::PtrOperator))
                return false;
            join_element(context, parts[i], out.operators);
        }
        declarator = parts[parts.size() - 1];
    }
    if (!declarator.is(SyntaxKind::NoptrDeclarator))
        return false;
    if (is_conversion(f)) {
        out.seq = SyntaxElement();
        out.operators.clear();
        conversion_type_syntax(context, declarator, out);
    }
    for (SyntaxElement c : declarator.elements()) {
        if (c.is(SyntaxKind::TrailingReturnType))
            out.trailing = c;
        /* a function returning a pointer to function, (*f(int))(char); not
           (f)(int) */
        if (c.is(SyntaxKind::PtrDeclarator))
            return false;
        if (c.is(SyntaxKind::ParametersAndQualifiers)) {
            for (SyntaxElement part : c.elements())
                if (part.is(SyntaxKind::TrailingReturnType))
                    out.trailing = part;
            out.parameters = c;
        }
    }
    return static_cast<bool>(out.parameters);
}

void keep_written_signature(Context &context, Function function)
{
    auto owner = function.member_of();
    bool lambda = owner && owner->is_closure();
    Location where = function.where();
    Location at = where;
    if (lambda) {
        where = owner->where();
        at = where;
    } else if (auto body = context.open_definition(function)) {
        at = *body;
    }
    if (context.kept_declaration(where))
        return;
    if (auto found = found_declaration(context, at))
        context.keep_declaration(where, context.kept_syntax(*found, true));
}

void keep_declared_syntax(Context &context, Location where,
                          SyntaxElement declaration)
{
    if (context.kept_declaration(where))
        return;
    /* (what declared_syntax and written_signature read of it: all but a
       body) */
    context.keep_declaration(where, context.kept_syntax(declaration, true));
}

bool written_signature(Context &context, Function function,
                       Optional<Class> injected, WrittenSignature &out)
{
    DeclaredSyntax declared;
    if (!declared_syntax(context, function, declared))
        return false;
    /* (a lambda with no lambda-declarator has no parameters) */
    if (declared.parameters && !written_parameters(context, declared.parameters,
                                                   injected, out.parameters))
        return false;
    auto owner = function.member_of();
    bool lambda = owner && owner->is_closure();
    /* [class.ctor]/1, [class.dtor]/1: a constructor's and a
       destructor's decl-specifiers name no return type; none is written */
    if (function.is_constructor() || function.name().is_destructor())
        return true;
    /* (a conversion function's type, where its syntax was not found) */
    if (is_conversion(function) && !declared.seq) {
        out.denoted = true;
        return true;
    }
    /* [impl.clang] a lambda's call operator in a member of a class
       template prints as one without a trailing return type ("auto
       C<int>::(lambda)::operator()(int) const [T = int]") */
    if (declared.trailing && lambda)
        declared.trailing = SyntaxElement();
    if (declared.trailing) {
        out.denoted = true;
        if (function.specialization() || injected)
            out.trailing_followed = written_type_id(context, declared.trailing,
                                                    injected, out.result);
        return true;
    }
    if (!declared.seq) {
        out.result.append("auto");
    } else if (!written_base(context, declared.seq, injected, out.result)) {
        return false;
    }
    if (!declared.operators.empty()) {
        out.result.append(" ");
        out.result.append(declared.operators);
    }
    return true;
}

/* the parameter-declarations of a parameters-and-qualifiers `list` */
static void parameter_declarations(SyntaxElement list,
                                   OwnedArray<SyntaxElement> &parameters)
{
    OwnedArray<SyntaxElement> pending;
    pending.append(list);
    for (uint32_t i = 0; i < pending.size(); i++)
        for (SyntaxElement c : pending[i].elements()) {
            if (!c.is_node())
                continue;
            if (c.is(SyntaxKind::ParameterDeclarationClause) ||
                c.is(SyntaxKind::ParameterDeclarationList))
                pending.append(c);
            else if (c.is(SyntaxKind::ParameterDeclaration))
                parameters.append(c);
        }
}

bool written_parameters_around(Context &context, Function function,
                               Optional<Class> injected, DiagnosticText &out)
{
    Optional<Declaration> pattern = Declaration(function).instantiated_from();
    if (auto s = function.specialization())
        pattern = s->of().origin().pattern();
    if (!pattern || !pattern->as_function()) {
        WrittenSignature written;
        if (!written_signature(context, function, injected, written))
            return false;
        out.append(written.parameters);
        return true;
    }
    DeclaredSyntax declared;
    OwnedArray<SyntaxElement> syntax;
    if (declared_syntax(context, function, declared) && declared.parameters)
        parameter_declarations(declared.parameters, syntax);
    OwnedArray<Type> denoted;
    for (Parameter p : function.parameters())
        denoted.append(p.type);
    ParameterList general = pattern->as_function()->parameters();
    uint32_t written = 0;
    for (Parameter p : general) {
        (void)p;
        written++;
    }
    uint32_t next = 0;
    uint32_t place = 0;
    for (Parameter p : general) {
        uint32_t count = 1;
        if (p.type.as_pack_expansion())
            count = denoted.size() + 1 - written;
        for (uint32_t i = 0; i < count && next < denoted.size(); i++) {
            if (next)
                out.append(", ");
            /* (the class template itself is no dependent type) */
            if (!(p.type == denoted[next]) || syntax.size() != written)
                context.append_type(out, denoted[next]);
            else if (!written_parameter(context, syntax[place], injected, out))
                return false;
            next++;
        }
        place++;
    }
    if (general.variadic()) {
        if (next)
            out.append(", ");
        out.append("...");
    }
    return true;
}

bool invented_parameter_name(Context &context, DiagnosticText &out,
                             Function function, uint32_t place)
{
    DeclaredSyntax declared;
    if (!declared_syntax(context, function, declared) || !declared.parameters)
        return false;
    OwnedArray<SyntaxElement> parameters;
    parameter_declarations(declared.parameters, parameters);
    for (SyntaxElement p : parameters) {
        SyntaxElement seq;
        SyntaxElement declarator;
        for (SyntaxElement c : p.elements()) {
            if (c.is(SyntaxKind::DeclSpecifierSeq))
                seq = c;
            else if (!c.is_token() || c.is_identifier())
                declarator = c;
        }
        if (!seq)
            continue;
        bool placeholder = false;
        for (TokenIndex t = seq.first_token(); t < seq.end_token(); t++)
            placeholder = placeholder || token_is(context, t, "auto");
        if (!placeholder)
            continue;
        if (place) {
            place--;
            continue;
        }
        if (!declarator)
            return false;
        /* its name: the declarator's last word */
        TokenIndex first = first_of(declarator);
        TokenIndex end = first;
        if (declarator.is_token())
            end++;
        else
            end = declarator.end_token();
        OwnedBuffer word;
        Optional<TokenIndex> named;
        for (TokenIndex t = first; t < end; t++) {
            spelled(context, t, word);
            if (word.size() && word_character(word.data()[0]) &&
                !token_is(context, t, "const"))
                named = t;
        }
        if (!named)
            return false;
        spelled(context, *named, word);
        out.append(word.data(), word.size());
        out.append(":auto");
        return true;
    }
    return false;
}

} // namespace cplusplus::sema2

} // extern "C++"
