/*
 * predefined-names.cpp: [dcl.fct.def.general]/8 __func__ and
 * [ext:clang_predefined_names] __FUNCTION__ and __PRETTY_FUNCTION__.
 *
 *     primary-expression:
 *         __func__
 *         __FUNCTION__
 *         __PRETTY_FUNCTION__
 *
 * [dcl.fct.def.general]/8: "The function-local predefined variable __func__
 * is defined as if a definition of the form
 *     static const char __func__[] = "function-name";
 * had been provided, where function-name is an implementation-defined
 * string."  [impl.clang]: the name is the function's unqualified name
 * (__func__, __FUNCTION__); outside a function body (clang warns) the
 * string is empty.
 *
 * __PRETTY_FUNCTION__ is [impl.clang]'s signature: "int ns::S::g(int) const",
 * "static void ns::S::h()", "virtual int B::v()", and a function template's
 * specialization as declared, with its arguments after:
 * "T tr(T) [T = int]".  The return and parameter types are the
 * declaration's as written (clang prints the pattern's types with their
 * sugar: typedef-names, a class template's injected-class-name as
 * "C<T>"), the const and volatile of a type first, an array parameter as a
 * pointer, no parameter name or default argument (a trailing return type
 * is the type it denotes); the function's scope is
 * its classes' canonical specializations ("ns::C<int>"), a lambda's
 * "f(int)::(lambda)::operator()(int) const"; then the template arguments
 * of the enclosing specializations, outermost first ([B = int, T = long]).
 * A type in the template arguments is canonical: a class's trailing
 * arguments equal to their defaults left out ("std::vector<int>",
 * "nlohmann::basic_json<>"), an inline namespace left out where it is
 * redundant (std::__1::vector is "std::vector"), std::nullptr_t, and an
 * instantiated specialization's preferred_name typedef ("std::string").  A
 * parameter of function type and an unusual declarator are not followed.
 */
#include <array>
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"

namespace cplusplus
{

static void append_identifier(SemanticAnalysis &a, uint32_t id,
                              OwnedBuffer &out)
{
    size_t length = 0;
    const char *s = a.identifier_text(id, &length);
    common::buffer_append(out.get(), s, length);
}

/* the name a function is declared with (a constructor's class name, ~ and
   the class name for a destructor, operator + its token) */
static void unqualified_function_name(SemanticAnalysis &a, sema::Function f,
                                      OwnedBuffer &out)
{
    const Entity &x = a.entity_table[f];
    if (x.special == Entity::SpecialMember::Destructor)
        common::buffer_string_append(out.get(), "~");
    if (x.special != Entity::SpecialMember::None) {
        const Entity &c = a.entity_table[x.enclosing];
        if (c.name)
            append_identifier(a, c.name, out);
        return;
    }
    if (x.operator_function) {
        common::buffer_string_append(out.get(), "operator");
        /* the call and subscript operators are two tokens */
        if (x.details().implemented == PreprocessingOpOrPunc::LeftParenthesis)
            common::buffer_string_append(out.get(), "()");
        else if (x.details().implemented == PreprocessingOpOrPunc::LeftBracket)
            common::buffer_string_append(out.get(), "[]");
        else if (x.details().implemented == co_await_operator)
            common::buffer_string_append(out.get(), " co_await");
        else
            common::buffer_string_append(
                out.get(),
                preprocessing_op_or_punc_spelling(x.details().implemented));
        return;
    }
    if (x.conversion_function) {
        /* the target type is spelled for a fundamental type or a class */
        common::buffer_string_append(out.get(), "operator ");
        const Type &r = a.type_table[a.type_table[x.type.unqualified()]
                                         .operand.unqualified()];
        if (r.kind == Type::Kind::Fundamental)
            common::buffer_string_append(out.get(),
                                         fundamental_type_name(r.fundamental));
        return;
    }
    if (x.name)
        append_identifier(a, x.name, out);
}

static void spell_arguments(SemanticAnalysis &a, sema::Class spec,
                            OwnedBuffer &out);

static void append(OwnedBuffer &out, const char *text)
{
    common::buffer_string_append(out.get(), text);
}

static void append_number(OwnedBuffer &out, uint64_t v)
{
    std::array<char, 24> digits;
    size_t n = 0;
    do {
        digits[n++] = static_cast<char>('0' + v % 10);
        v /= 10;
    } while (v);
    while (n)
        common::buffer_append(out.get(), &digits[--n], 1);
}

static void spell_type(SemanticAnalysis &a, QualifiedType t, OwnedBuffer &decl,
                       OwnedBuffer &out);
static void spell_argument(SemanticAnalysis &a, sema::Declared spec, uint32_t i,
                           uint32_t element, OwnedBuffer &out);
static void type_scope_prefix(SemanticAnalysis &a, sema::Scope e,
                              Optional<sema::Declared> child, OwnedBuffer &out);

/* the arguments of a specialization: "<int, 3>" (the pack's elements
   flat); a function template's own go in brackets, named */
static void spell_arguments(SemanticAnalysis &a, sema::Class spec,
                            OwnedBuffer &out)
{
    bool first = true;
    uint32_t count = a.shown_template_arguments(spec);
    for (uint32_t i = 0; i < count; i++) {
        uint32_t pack = a.specialization_pack(spec, i);
        uint32_t n = 1;
        if (pack)
            n = pack - 1;
        for (uint32_t k = 0; k < n; k++) {
            if (!first)
                append(out, ", ");
            first = false;
            if (pack)
                spell_argument(a, spec, i, k + 1, out);
            else
                spell_argument(a, spec, i, 0, out);
        }
    }
}

static void spell_argument(SemanticAnalysis &a, sema::Declared spec, uint32_t i,
                           uint32_t element, OwnedBuffer &out)
{
    uint64_t v = 0;
    bool negative = false;
    uint32_t parameter = 0;
    Optional<sema::Declared> named;
    if (a.specialization_template_name(spec, i, named, parameter, element)) {
        /* a template template-argument: the template's name */
        if (!named) {
            a.pretty_sugar_lost = true;
            return;
        }
        type_scope_prefix(a, a.entity_table[named].enclosing, named, out);
        append_identifier(a, a.entity_table[named].name, out);
        return;
    }
    if (!a.specialization_value(spec, i, v, negative, parameter, element)) {
        OwnedBuffer none;
        spell_type(a, a.specialization_argument(spec, i, element), none, out);
        return;
    }
    QualifiedType t = a.specialization_argument(spec, i, element);
    const Type &r = a.type_table[t.unqualified()];
    if (r.kind == Type::Kind::Fundamental &&
        r.fundamental == FundamentalType::Bool) {
        if (v)
            append(out, "true");
        else
            append(out, "false");
        return;
    }
    if (r.kind == Type::Kind::Fundamental &&
        r.fundamental == FundamentalType::Char) {
        /* (an escape: not followed) */
        if (negative || v < ' ' || v > '~' || v == '\'' || v == '\\') {
            a.pretty_sugar_lost = true;
            return;
        }
        const std::array<char, 4> quoted = {'\'', static_cast<char>(v), '\'',
                                            0};
        append(out, quoted.data());
        return;
    }
    if (negative)
        append(out, "-");
    append_number(out, v);
    if (r.kind == Type::Kind::Fundamental) {
        switch (r.fundamental) {
        case FundamentalType::UnsignedInt:
            append(out, "U");
            break;
        case FundamentalType::LongInt:
            append(out, "L");
            break;
        case FundamentalType::UnsignedLongInt:
            append(out, "UL");
            break;
        case FundamentalType::LongLongInt:
            append(out, "LL");
            break;
        case FundamentalType::UnsignedLongLongInt:
            append(out, "ULL");
            break;
        default:
            break;
        }
    }
}

/* the scopes of a type's class (or of a template) spelled in a template
   argument, child the entity in it named next: every namespace but an
   inline one that is redundant (clang leaves one out where its enclosing
   namespace's lookup of the next name finds no other entity), classes with
   their arguments */
static void type_scope_prefix(SemanticAnalysis &a, sema::Scope e,
                              Optional<sema::Declared> child, OwnedBuffer &out)
{
    for (; !e.is_global(); e = a.entity_table[e].enclosing) {
        const Entity &x = a.entity_table[e];
        if (x.kind != Entity::Kind::NamespaceEntity &&
            x.kind != Entity::Kind::ClassType)
            continue;
        /* (an inline namespace is redundant where its enclosing namespace
           finds the next name to the same entity, or to none other) */
        if (x.inline_ && x.kind == Entity::Kind::NamespaceEntity) {
            Optional<sema::Declared> found;
            if (child && a.entity_table[child.value()].name)
                found = x.enclosing.bound(a.entity_table[child.value()].name);
            if (!found || found.value() == child.value())
                continue;
        }
        type_scope_prefix(a, x.enclosing, e.declared(), out);
        if (x.name)
            append_identifier(a, x.name, out);
        else if (x.details().lambda)
            common::buffer_string_append(out.get(), "(lambda)");
        else if (x.kind == Entity::Kind::ClassType)
            common::buffer_string_append(out.get(), "(unnamed struct)");
        else
            common::buffer_string_append(out.get(), "(anonymous namespace)");
        if (x.kind == Entity::Kind::ClassType && x.instantiation &&
            a.specialized_template(e)) {
            common::buffer_string_append(out.get(), "<");
            spell_arguments(a, e.to_class(), out);
            common::buffer_string_append(out.get(), ">");
        }
        common::buffer_string_append(out.get(), "::");
        return;
    }
}

static bool spelled_token(SemanticAnalysis &a, TokenIndex t, const char *w);

/* " at FILE:LINE:COLUMN": where the closure type, class or enumeration e that
   has no name is written, its lambda-introducer or its key */
static void spell_place(SemanticAnalysis &a, sema::Declared e, OwnedBuffer &out)
{
    const Entity &x = a.entity_table[e];
    SourcePosition p = {};
    if (const SyntaxRef lambda = x.details().lambda) {
        p = a.token_position(lambda.first_token());
    } else if (x.kind == Entity::Kind::ClassType) {
        p = a.class_definition_position(a.class_of(e));
    } else if (x.first_declaration) {
        /* (one of several in the declaration is not told apart) */
        const SyntaxRef n =
            a.entity_table.declaration(x.first_declaration).node;
        uint32_t keys = 0;
        for (TokenIndex t = n.first_token(); t < n.end_token(); t++)
            if (spelled_token(a, t, "enum") && (spelled_token(a, t + 1, "{") ||
                                                spelled_token(a, t + 1, ":"))) {
                p = a.token_position(t);
                keys++;
            }
        if (keys != 1)
            p = {};
    }
    if (!p.file_name) {
        a.pretty_sugar_lost = true;
        return;
    }
    append(out, " at ");
    append(out, p.file_name);
    append(out, ":");
    append_number(out, p.line);
    append(out, ":");
    append_number(out, p.column);
}

static void spell_class(SemanticAnalysis &a, sema::Declared e, OwnedBuffer &out)
{
    const Entity &x = a.entity_table[e];
    /* a preferred name of its template that denotes it, once the
       specialization is instantiated (clang's specialization takes the
       attribute from its pattern then; one only named keeps its own) */
    if (x.instantiation && x.kind == Entity::Kind::ClassType &&
        a.entity_table[e].details().size && a.specialized_template(e))
        for (const SemanticAnalysis::PreferredName &p : a.preferred_names) {
            if (p.template_entity != a.index_of(a.specialized_template(e)))
                continue;
            const Entity &n = a.entity_table[p.name];
            const Type &r = a.type_table[n.type.unqualified()];
            if (n.type.cv() || r.kind != Type::Kind::ClassType || r.entity != e)
                continue;
            type_scope_prefix(a, n.enclosing, a.declared_or_none(p.name), out);
            append_identifier(a, n.name, out);
            return;
        }
    type_scope_prefix(a, x.enclosing, e, out);
    if (x.name) {
        append_identifier(a, x.name, out);
    } else {
        if (x.details().lambda)
            append(out, "(lambda");
        else if (x.kind == Entity::Kind::Enumeration)
            append(out, "(unnamed enum");
        else if (x.union_)
            append(out, "(unnamed union");
        else
            append(out, "(unnamed struct");
        spell_place(a, e, out);
        append(out, ")");
    }
    if (x.instantiation && a.specialized_template(e)) {
        append(out, "<");
        spell_arguments(a, a.class_of(e), out);
        append(out, ">");
    }
}

/* [impl.clang]: t as a declaration of `decl`: the declarator text so far
   (a name, "*", "(&)[3]", ...), which the type completes */
static void spell_type(SemanticAnalysis &a, QualifiedType t, OwnedBuffer &decl,
                       OwnedBuffer &out)
{
    const Type &r = a.type_table[t.unqualified()];
    OwnedBuffer next;
    auto cv = [&](OwnedBuffer &to) {
        if (t.cv().has(cv_const))
            append(to, "const");
        if (t.cv().has(cv_volatile)) {
            if (t.cv().has(cv_const))
                append(to, " ");
            append(to, "volatile");
        }
    };
    auto join = [&](OwnedBuffer &to, const char *head) {
        append(to, head);
        if (decl.size()) {
            if (t.cv() && head[0])
                append(to, " ");
            common::buffer_append(to.get(), decl.data(), decl.size());
        }
    };
    switch (r.kind) {
    case Type::Kind::Pointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference: {
        const char *mark = "*";
        if (r.kind == Type::Kind::LvalueReference)
            mark = "&";
        if (r.kind == Type::Kind::RvalueReference)
            mark = "&&";
        const Type &to = a.type_table[r.operand.unqualified()];
        bool wrap =
            to.kind == Type::Kind::Array || to.kind == Type::Kind::Function;
        if (wrap)
            append(next, "(");
        append(next, mark);
        cv(next);
        if (t.cv() && decl.size())
            append(next, " ");
        common::buffer_append(next.get(), decl.data(), decl.size());
        if (wrap)
            append(next, ")");
        spell_type(a, r.operand, next, out);
        return;
    }
    case Type::Kind::PointerToMember: {
        spell_class(a, a.declared_of(r.entity), next);
        append(next, "::*");
        if (decl.size())
            common::buffer_append(next.get(), decl.data(), decl.size());
        spell_type(a, r.operand, next, out);
        return;
    }
    case Type::Kind::Array:
        common::buffer_append(next.get(), decl.data(), decl.size());
        append(next, "[");
        if (r.bound_known)
            append_number(next, r.bound);
        append(next, "]");
        spell_type(a, r.operand, next, out);
        return;
    case Type::Kind::Function: {
        common::buffer_append(next.get(), decl.data(), decl.size());
        append(next, "(");
        CheckedSpan<const QualifiedType> p =
            a.type_table.parameters(t.unqualified());
        for (uint32_t i = 0; i < r.parameter_count; i++) {
            OwnedBuffer none;
            if (i)
                append(next, ", ");
            spell_type(a, p[i], none, next);
        }
        if (r.variadic && r.parameter_count)
            append(next, ", ...");
        else if (r.variadic)
            append(next, "...");
        append(next, ")");
        /* [conv.fctptr]/1: clang prints the non-throwing specification */
        if (r.non_throwing)
            append(next, " noexcept");
        spell_type(a, r.operand, next, out);
        return;
    }
    default:
        break;
    }
    OwnedBuffer base;
    if (t.cv().has(cv_const))
        append(base, "const ");
    if (t.cv().has(cv_volatile))
        append(base, "volatile ");
    switch (r.kind) {
    case Type::Kind::Fundamental:
        /* [impl.clang] std::nullptr_t, as clang prints decltype(nullptr) */
        if (r.fundamental == FundamentalType::StdNullptrT)
            append(base, "std::nullptr_t");
        else
            append(base, fundamental_type_name(r.fundamental));
        break;
    case Type::Kind::ClassType:
    case Type::Kind::Enumeration:
        spell_class(a, a.declared_of(r.entity), base);
        break;
    case Type::Kind::TemplateParameter:
        append_identifier(a, a.entity_table[r.entity].name, base);
        break;
    case Type::Kind::PackExpansion:
        spell_type(a, r.operand, next, base);
        append(base, "...");
        break;
    case Type::Kind::Placeholder:
        append(base, "auto");
        break;
    case Type::Kind::Complex: {
        /* [ext:gnu_complex] */
        OwnedBuffer element;
        append(base, "_Complex ");
        spell_type(a, r.operand, element, base);
        break;
    }
    default:
        append(base, "auto");
        break;
    }
    (void)join;
    common::buffer_append(out.get(), base.data(), base.size());
    if (decl.size()) {
        append(out, " ");
        common::buffer_append(out.get(), decl.data(), decl.size());
    }
}

/* "[T = int, N = 3]" for the template template_ whose specialization spec
   is (a pack as "Ts = <int, double>") */
static bool word_character(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

static bool spelled_token(SemanticAnalysis &a, TokenIndex t, const char *w)
{
    OwnedBuffer spelled;
    a.token_spelling(t, spelled.get());
    size_t n = strlen(w);
    return spelled.size() == n && !memcmp(spelled.data(), w, n);
}

/* the name clang prints for the invented template parameter of an auto
   parameter (named by its parameter declaration's invented_parameter_name
   id): "x:auto" for the parameter x, "auto:N" for an unnamed one, N its
   place in the template parameters counted from 1 */
static bool spell_invented(SemanticAnalysis &a, SyntaxElement list,
                           uint32_t &place, OwnedBuffer &out)
{
    for (SyntaxElement c : list.elements()) {
        if (c.is(SyntaxKind::ParameterDeclarationClause) ||
            c.is(SyntaxKind::ParameterDeclarationList)) {
            if (spell_invented(a, c, place, out))
                return true;
            continue;
        }
        if (!c.is(SyntaxKind::ParameterDeclaration))
            continue;
        SyntaxElement seq, declarator;
        for (SyntaxElement d : c.elements()) {
            if (d.is(SyntaxKind::DeclSpecifierSeq))
                seq = d;
            else if (!d.is_token() || d.is_identifier())
                declarator = d;
        }
        if (!seq)
            continue;
        bool placeholder = false;
        SyntaxRef declared_seq = seq;
        for (TokenIndex t = declared_seq.first_token();
             t < declared_seq.end_token(); t++)
            if (spelled_token(a, t, "auto"))
                placeholder = true;
        if (!placeholder)
            continue;
        if (place) {
            place--;
            continue;
        }
        if (!declarator)
            return false;
        TokenIndex first = 0, end = 0;
        if (declarator.is_token()) {
            first = declarator.token();
            end = first + 1;
        } else {
            SyntaxRef declared = declarator;
            first = declared.first_token();
            end = declared.end_token();
        }
        for (TokenIndex t = end; t-- > first;) {
            OwnedBuffer word;
            a.token_spelling(t, word.get());
            if (!word.size() ||
                !word_character(static_cast<char>(word.data()[0])) ||
                (word.size() == 5 && !memcmp(word.data(), "const", 5)))
                continue;
            common::buffer_append(out.get(), word.data(), word.size());
            append(out, ":auto");
            return true;
        }
        return false;
    }
    return false;
}

static void spell_bindings(SemanticAnalysis &a, sema::Declared tmpl,
                           sema::Declared spec, bool &any, OwnedBuffer &out,
                           SyntaxElement lambda_parameters = SyntaxElement())
{
    uint32_t count = a.specialization_argument_count(spec);
    for (uint32_t i = 0; i < count; i++) {
        /* [impl.clang] clang leaves an unnamed template-parameter out */
        if (!a.template_parameter_name(tmpl, i))
            continue;
        if (any)
            append(out, ", ");
        else
            append(out, " [");
        any = true;
        size_t length = 0;
        const char *named =
            a.identifier_text(a.template_parameter_name(tmpl, i), &length);
        if (length > 5 && !memcmp(named, "auto:", 5)) {
            uint32_t place = i;
            if (!lambda_parameters ||
                !spell_invented(a, lambda_parameters, place, out)) {
                append(out, "auto:");
                std::array<char, 12> digits{};
                int n = snprintf(digits.data(), digits.size(), "%u", i + 1);
                common::buffer_append(out.get(), digits.data(),
                                      static_cast<size_t>(n));
            }
        } else {
            append_identifier(a, a.template_parameter_name(tmpl, i), out);
        }
        append(out, " = ");
        uint32_t pack = a.specialization_pack(spec, i);
        if (!pack) {
            spell_argument(a, spec, i, 0, out);
            continue;
        }
        append(out, "<");
        for (uint32_t k = 1; k < pack; k++) {
            if (k > 1)
                append(out, ", ");
            spell_argument(a, spec, i, k, out);
        }
        append(out, ">");
    }
}

/* clang's spacing of a printed type: a piece joins the text so far with
   a space between words, before a * or & that follows a word or a closing
   >, and after a comma */
static void join(OwnedBuffer &out, const char *s, size_t n)
{
    if (!n)
        return;
    if (out.size()) {
        char p = static_cast<char>(out.data()[out.size() - 1]);
        char q = s[0];
        bool pw = word_character(p), qw = word_character(q);
        bool space = (pw && qw) ||
                     ((pw || p == '>') && (q == '*' || q == '&')) || p == ',' ||
                     (p == '>' && qw);
        if (space)
            common::buffer_append(out.get(), " ", 1);
    }
    common::buffer_append(out.get(), s, n);
}

/* the template argument that identifier t names in specialization f or in a
   class around it: argument `index` of `specialization` */
static bool argument_named(SemanticAnalysis &a, sema::Function f, TokenIndex t,
                           Optional<sema::Declared> &specialization,
                           uint32_t &index)
{
    if (t.index() && spelled_token(a, t - 1, "::"))
        return false;
    const uint32_t name = a.token_identifier(t);
    if (!name)
        return false;
    for (sema::Scope e = a.scope_at(f); !e.is_global(); e = e.parent()) {
        if (!a.entity_table[e].instantiation || !a.specialized_template(e))
            continue;
        const sema::Declared made = e.declared();
        const sema::Declared pattern = a.specialized_template(e).value();
        for (index = 0; index < a.specialization_argument_count(made); index++)
            if (a.template_parameter_name(pattern, index) == name) {
                specialization = made;
                return true;
            }
    }
    return false;
}

static void join_token(SemanticAnalysis &a, TokenIndex t, OwnedBuffer &out)
{
    OwnedBuffer spelled;
    Optional<sema::Declared> specialization;
    uint32_t index = 0;
    if (a.pretty_substituted && argument_named(a, a.pretty_substituted.value(),
                                               t, specialization, index)) {
        const sema::Declared made = specialization.value();
        /* (its text stands where the name did: not for a type spelled around
           its declarator, but where it is a whole template argument, nor for
           a pack) */
        const Type::Kind kind =
            a.type_table[a.specialization_argument(made, index).unqualified()]
                .kind;
        const bool whole =
            t.index() &&
            (spelled_token(a, t - 1, "<") || spelled_token(a, t - 1, ",")) &&
            (spelled_token(a, t + 1, ">") || spelled_token(a, t + 1, ","));
        const bool qualified =
            spelled_token(a, t + 1, "const") ||
            spelled_token(a, t + 1, "volatile") ||
            (t.index() && (spelled_token(a, t - 1, "const") ||
                           spelled_token(a, t - 1, "volatile")));
        const bool pointer =
            kind == Type::Kind::Pointer || kind == Type::Kind::PointerToMember;
        const bool around = kind == Type::Kind::LvalueReference ||
                            kind == Type::Kind::RvalueReference ||
                            kind == Type::Kind::Array ||
                            kind == Type::Kind::Function;
        if (a.specialization_pack(made, index) ||
            (!whole && (around || (qualified && pointer)))) {
            a.pretty_sugar_lost = true;
            return;
        }
        spell_argument(a, made, index, 0, spelled);
        join(out, spelled.data(), spelled.size());
        return;
    }
    a.token_spelling(t, spelled.get());
    join(out, spelled.data(), spelled.size());
}

/* the tokens of element e, joined */
static void join_element(SemanticAnalysis &a, SyntaxElement e, OwnedBuffer &out)
{
    if (e.is_token()) {
        join_token(a, e.token(), out);
        return;
    }
    for (TokenIndex t = e.first_token(); t < e.end_token(); t++)
        join_token(a, t, out);
}

/* the class template whose specialization encloses f (its
   injected-class-name, which clang prints with the template's parameters,
   C<T, U>), 0 if none */
static Optional<sema::Class> enclosing_specialization(SemanticAnalysis &a,
                                                      sema::Function f)
{
    for (sema::Scope e = a.declaring_scope(f); !e.is_global(); e = e.parent())
        if (a.entity_table[e].kind == Entity::Kind::ClassType &&
            a.entity_table[e].instantiation && a.specialized_template(e))
            return e.to_class();
    return {};
}

/* a decl-specifier-seq as a type: the specifiers that are no type's left
   out, const and volatile first; false for one not followed */
static bool written_base(SemanticAnalysis &a, SyntaxElement seq,
                         sema::Function f, OwnedBuffer &out)
{
    static const auto dropped = std::to_array<const char *const>({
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
    bool is_const = false, is_volatile = false;
    OwnedBuffer text;
    const Optional<sema::Class> injected = enclosing_specialization(a, f);
    OwnedArray<SyntaxElement> specifiers;
    listed_elements(seq, specifiers);
    for (uint32_t i = 0; i < specifiers.size(); i++) {
        SyntaxElement c = specifiers[i];
        TokenIndex first = 0;
        if (c.is_token())
            first = c.token();
        else
            first = c.first_token();
        if (spelled_token(a, first, "__attribute__") ||
            spelled_token(a, first, "[") || spelled_token(a, first, "[[") ||
            spelled_token(a, first, "alignas") ||
            spelled_token(a, first, "__declspec") ||
            spelled_token(a, first, "explicit"))
            continue;
        if (c.is_token()) {
            bool drop = false;
            for (const char *d : dropped)
                if (spelled_token(a, first, d))
                    drop = true;
            if (drop)
                continue;
            if (spelled_token(a, first, "const")) {
                is_const = true;
                continue;
            }
            if (spelled_token(a, first, "volatile")) {
                is_volatile = true;
                continue;
            }
            join_token(a, first, text);
            /* C alone in a member of C<T>: C<T> */
            if (injected && c.is_identifier() &&
                a.token_identifier(first) ==
                    a.entity_table[injected.value()].name &&
                (i + 1 >= specifiers.size() || !specifiers[i + 1].is_token() ||
                 !spelled_token(a, specifiers[i + 1].token(), "<"))) {
                if (a.pretty_substituted) {
                    append(text, "<");
                    spell_arguments(a, injected.value(), text);
                    append(text, ">");
                    continue;
                }
                sema::Declared t =
                    a.specialized_template(injected.value()).value();
                uint32_t count =
                    a.specialization_argument_count(injected.value());
                common::buffer_string_append(text.get(), "<");
                for (uint32_t k = 0; k < count; k++) {
                    if (k)
                        common::buffer_string_append(text.get(), ", ");
                    uint32_t name = a.template_parameter_name(t, k);
                    if (!name)
                        return false;
                    append_identifier(a, name, text);
                    if (a.specialization_pack(injected.value(), k))
                        common::buffer_string_append(text.get(), "...");
                }
                common::buffer_string_append(text.get(), ">");
            }
            continue;
        }
        join_element(a, c, text);
    }
    if (!text.size())
        return false;
    if (is_const)
        append(out, "const ");
    if (is_volatile)
        append(out, "volatile ");
    common::buffer_append(out.get(), text.data(), text.size());
    return true;
}

static bool written_parameters(SemanticAnalysis &a, SyntaxElement list,
                               sema::Function f, OwnedBuffer &out);

/* the declarator of a parameter (or a return type's ptr-operators), its
   name left out; array: set for a declarator whose outermost part is an
   array (a parameter's, which is adjusted to a pointer) */
static bool written_declarator(SemanticAnalysis &a, SyntaxElement d,
                               sema::Function f, OwnedBuffer &out, bool top,
                               bool &array)
{
    if (d.is_token()) {
        if (d.is_identifier())
            return true;
        if (spelled_token(a, d.token(), "..."))
            join(out, "...", 3);
        else
            join_token(a, d.token(), out);
        return true;
    }
    if (d.is(SyntaxKind::PtrOperator)) {
        join_element(a, d, out);
        return true;
    }
    if (d.is(SyntaxKind::ParametersAndQualifiers)) {
        /* a function type's parameters ((*)(int)); a parameter of function
           type, adjusted to a pointer, is not followed */
        if (top)
            return false;
        OwnedBuffer list;
        if (!written_parameters(a, d, f, list))
            return false;
        common::buffer_append(out.get(), "(", 1);
        common::buffer_append(out.get(), list.data(), list.size());
        common::buffer_append(out.get(), ")", 1);
        return true;
    }
    if (d.is(SyntaxKind::QualifiedId))
        return true;
    bool brackets = false;
    /* (a group, (&a)[3]: the brackets after it are the type's, not the
       parameter's array) */
    bool grouped = false;
    for (SyntaxElement part : d.elements())
        if (part.is_token() && spelled_token(a, part.token(), "("))
            grouped = true;
    OwnedArray<SyntaxElement> parts;
    listed_elements(d, parts);
    for (uint32_t i = 0; i < parts.size(); i++) {
        SyntaxElement c = parts[i];
        if (c.is_token() && spelled_token(a, c.token(), "[")) {
            brackets = true;
            if (top && d.is(SyntaxKind::NoptrDeclarator) && !grouped) {
                array = true;
                /* the bound is dropped with the adjustment */
                while (i < parts.size() &&
                       !(parts[i].is_token() &&
                         spelled_token(a, parts[i].token(), "]")))
                    i++;
                continue;
            }
            join(out, "[", 1);
            continue;
        }
        if (c.is_token() && spelled_token(a, c.token(), "]")) {
            brackets = false;
            join(out, "]", 1);
            continue;
        }
        if (brackets) {
            join_element(a, c, out);
            continue;
        }
        if (c.is_token() && spelled_token(a, c.token(), "(")) {
            common::buffer_append(out.get(), "(", 1);
            continue;
        }
        if (c.is_token() && spelled_token(a, c.token(), ")")) {
            common::buffer_append(out.get(), ")", 1);
            continue;
        }
        /* (the outermost part is the noptr-declarator of the name, under
           ptr-operators: a group's inner declarator, or the function type
           after it, is not) */
        bool inner_top = top && !c.is(SyntaxKind::PtrOperator) &&
                         (d.is(SyntaxKind::PtrDeclarator) ||
                          (d.is(SyntaxKind::NoptrDeclarator) && !grouped));
        if (!written_declarator(a, c, f, out, inner_top, array))
            return false;
    }
    return true;
}

/* one parameter-declaration as clang prints its type */
static bool written_parameter(SemanticAnalysis &a, SyntaxElement p,
                              sema::Function f, OwnedBuffer &out)
{
    if (!p.is(SyntaxKind::ParameterDeclaration))
        return false;
    SyntaxElement seq;
    SyntaxElement declarator;
    for (SyntaxElement c : p.elements()) {
        if (c.is(SyntaxKind::DeclSpecifierSeq)) {
            seq = c;
            continue;
        }
        if (c.is_token() && spelled_token(a, c.token(), "="))
            break;
        if (!declarator)
            declarator = c;
    }
    if (!seq)
        return false;
    OwnedBuffer base;
    if (!written_base(a, seq, f, base))
        return false;
    OwnedBuffer d;
    bool array = false;
    if (declarator && !written_declarator(a, declarator, f, d, true, array))
        return false;
    if (array)
        join(d, "*", 1);
    common::buffer_append(out.get(), base.data(), base.size());
    if (d.size()) {
        char q = static_cast<char>(d.data()[0]);
        if (q != '.')
            common::buffer_append(out.get(), " ", 1);
        common::buffer_append(out.get(), d.data(), d.size());
    }
    return true;
}

/* the parameter types of a parameters-and-qualifiers (or lambda-declarator)
   list, "(int, const char *)" without the parentheses */
static bool written_parameters(SemanticAnalysis &a, SyntaxElement list,
                               sema::Function f, OwnedBuffer &out)
{
    bool first = true;
    /* (a ... right after a parameter-declaration expands it, R...; one
       after a comma, or alone, is the ellipsis) */
    bool after_parameter = false;
    for (SyntaxElement c : list.elements()) {
        if (c.is_token()) {
            if (spelled_token(a, c.token(), "...")) {
                /* (R... with no comma, of a function that is not
                   variadic: the pack's expansion) */
                bool expands =
                    after_parameter ||
                    (!first && c.token() > 0 &&
                     !spelled_token(a, c.token() - 1, ",") &&
                     !a.type_table[a.entity_table[f].type.unqualified()]
                          .variadic);
                if (expands)
                    append(out, "...");
                else {
                    if (!first)
                        append(out, ", ");
                    append(out, "...");
                }
                first = false;
            }
            after_parameter = false;
            continue;
        }
        after_parameter = c.is(SyntaxKind::ParameterDeclaration);
        if (c.is(SyntaxKind::ParameterDeclarationClause) ||
            c.is(SyntaxKind::ParameterDeclarationList)) {
            OwnedBuffer inner;
            if (!written_parameters(a, c, f, inner))
                return false;
            if (inner.size()) {
                if (!first)
                    append(out, ", ");
                common::buffer_append(out.get(), inner.data(), inner.size());
                first = false;
            }
            continue;
        }
        if (c.is(SyntaxKind::ParameterDeclaration)) {
            if (!first)
                append(out, ", ");
            if (!written_parameter(a, c, f, out))
                return false;
            first = false;
            continue;
        }
    }
    /* (void): no parameter */
    if (out.size() == 4 && !memcmp(out.data(), "void", 4))
        out.get()->n = 0;
    return true;
}

static TokenIndex specifiers_end(SyntaxElement seq)
{
    if (seq.is_token())
        return seq.token() + 1;
    return seq.end_token();
}

/* whether the parameter-declaration p names an auto or a template parameter
   of f's own */
static bool names_own_parameter(SemanticAnalysis &a, SyntaxElement p,
                                sema::Function f)
{
    const Optional<sema::Declared> pattern = a.specialized_template(f);
    for (TokenIndex t = p.first_token(); t < p.end_token(); t++) {
        if (spelled_token(a, t, "auto"))
            return true;
        const uint32_t name = a.token_identifier(t);
        if (!name || !pattern)
            continue;
        /* (a pack without elements has no argument) */
        for (uint32_t i = 0; i < a.template_parameter_count(pattern.value());
             i++)
            if (a.template_parameter_name(pattern.value(), i) == name)
                return true;
    }
    return false;
}

/* whether the ellipsis of parameter-declaration p follows it, outside its
   syntax: (T...) reads as (T, ...) until T is known to be a pack
   ([dcl.fct]/17) */
static bool ellipsis_after(SemanticAnalysis &a, SyntaxElement p)
{
    return spelled_token(a, p.end_token(), "...");
}

/* [impl.clang] of the lambda with call operator f, the innermost generic one
   among it and those around it, and the function around that: the parameters
   of f print with that function's template arguments and keep the names of the
   generic lambda's own.  None where no lambda is generic: as written */
struct GenericLambda {
    sema::Function generic;
    sema::Function around;
};
static Optional<GenericLambda> innermost_generic_lambda(SemanticAnalysis &a,
                                                        sema::Function f)
{
    Optional<sema::Function> generic;
    if (a.pretty_as_written)
        return {};
    if (a.entity_table[f].instantiation)
        generic = f;
    for (sema::Scope e = a.scope_at(a.entity_table[f].enclosing).parent();
         !e.is_global(); e = e.parent()) {
        const Entity &x = a.entity_table[e];
        if (x.kind != Entity::Kind::Function)
            continue;
        const sema::Function function = a.function_of(e.index());
        if (generic)
            return GenericLambda{.generic = generic.value(),
                                 .around = function};
        const Entity &c = a.entity_table[x.enclosing];
        if (x.instantiation && c.kind == Entity::Kind::ClassType &&
            c.details().lambda)
            generic = function;
    }
    return {};
}

/* whether the parameter-declaration p declares a pack: an ellipsis in its
   declarator before the name (or its place), not one that expands a pack
   within a function type's parameters or is that type's own */
static bool declares_pack(SemanticAnalysis &a, SyntaxElement p,
                          TokenIndex declarator)
{
    for (TokenIndex t = declarator;
         t < p.end_token() && !spelled_token(a, t, "="); t++) {
        if (!spelled_token(a, t, "..."))
            continue;
        if (t == declarator)
            return true;
        for (const char *before : {"*", "&", "&&", "const", "volatile"})
            if (spelled_token(a, t - 1, before))
                return true;
    }
    return false;
}

/* [impl.clang] the parameter types of f, a function around the one that is
   printed: as written, but a specialization's with its arguments in the place
   of the template parameters.  Of a lambda printed itself: lambda is
   innermost_generic_lambda's, whose own template parameters stay */
static bool enclosing_parameters(SemanticAnalysis &a, SyntaxElement list,
                                 sema::Function f, OwnedBuffer &out,
                                 const Optional<GenericLambda> &lambda = {})
{
    bool specialized = false;
    for (sema::Scope e = a.scope_at(f); !e.is_global(); e = e.parent())
        specialized = specialized || a.entity_table[e].instantiation;
    if (!specialized || a.pretty_as_written)
        return written_parameters(a, list, f, out);
    OwnedArray<SyntaxElement> declared, work;
    for (SyntaxElement part : list.elements()) {
        if (part.is(PreprocessingOpOrPunc::RightParenthesis))
            break;
        work.append(part);
    }
    for (uint32_t i = 0; i < work.size(); i++) {
        const SyntaxElement part = work[i];
        if (part.is(SyntaxKind::ParameterDeclaration))
            declared.append(part);
        else if (part.is_node())
            for (SyntaxElement one : part.elements())
                work.append(one);
    }
    const Type &type = a.type_table[a.entity_table[f].type.unqualified()];
    OwnedArray<QualifiedType> types;
    for (QualifiedType t :
         a.type_table.parameters(a.entity_table[f].type.unqualified()))
        types.append(t);
    const bool variadic = type.variadic;
    /* (no parameters, or (void); else a pack without elements) */
    if (types.empty() && !variadic &&
        (!lambda || declared.empty() ||
         !names_own_parameter(a, declared.back(), lambda.value().generic)))
        return true;
    ScopedValue<Optional<sema::Function>> substituted(
        a.pretty_substituted, Optional<sema::Function>(f));
    uint32_t next = 0, packs = 0;
    bool written_any = false;
    for (SyntaxElement p : declared) {
        SyntaxElement seq;
        for (SyntaxElement part : p.elements())
            if (part.is(SyntaxKind::DeclSpecifierSeq))
                seq = part;
        if (!seq)
            return false;
        const bool after = !variadic && ellipsis_after(a, p);
        const bool pack = after || declares_pack(a, p, specifiers_end(seq));
        /* (an expansion in it is spelled from the type, which has the
           elements) */
        bool expanded = pack, bare = true;
        for (TokenIndex t = p.first_token(); t < specifiers_end(seq); t++)
            expanded = expanded || spelled_token(a, t, "...");
        for (TokenIndex t = specifiers_end(seq);
             t < p.end_token() && !spelled_token(a, t, "="); t++) {
            expanded = expanded || spelled_token(a, t, "...");
            for (const char *operation : {"*", "&", "&&", "[", "("})
                bare = bare && !spelled_token(a, t, operation);
        }
        /* the type-specifier alone: T or auto, whose argument may be spelled
           around the declarator */
        bool alone = true;
        uint32_t named = 0;
        Qualifiers cv = cv_none;
        OwnedArray<SyntaxElement> specifiers;
        listed_elements(seq, specifiers);
        for (SyntaxElement s : specifiers) {
            Optional<sema::Declared> specialization;
            uint32_t index = 0;
            if (s.is(StandardKeyword::Const))
                cv |= cv_const;
            else if (s.is(StandardKeyword::Volatile))
                cv |= cv_volatile;
            else if (s.is(StandardKeyword::Auto) ||
                     (s.is_identifier() &&
                      argument_named(a, f, s.token(), specialization, index)))
                named++;
            else
                alone = false;
        }
        uint32_t count = 1;
        if (pack) {
            if (packs++ || types.size() + 1 < declared.size())
                return false;
            count = types.size() + 1 - declared.size();
        }
        alone = alone && named == 1;
        if (lambda && names_own_parameter(a, p, lambda.value().generic)) {
            if (next + count > types.size())
                return false;
            if (written_any)
                append(out, ", ");
            written_any = true;
            ScopedValue<Optional<sema::Function>> outer(
                a.pretty_substituted,
                Optional<sema::Function>(lambda.value().around));
            if (!written_parameter(a, p, f, out))
                return false;
            if (after)
                append(out, "...");
            next += count;
            continue;
        }
        if (next + count > types.size())
            return false;
        for (uint32_t end = next + count; next < end; next++) {
            if (written_any)
                append(out, ", ");
            written_any = true;
            if (!alone && !expanded) {
                if (!written_parameter(a, p, f, out))
                    return false;
                continue;
            }
            /* (the function's type has not the parameter's own const) */
            Qualifiers of_type = types[next].cv();
            if (bare)
                of_type |= cv;
            OwnedBuffer none;
            spell_type(a,
                       QualifiedType::make(types[next].unqualified(), of_type),
                       none, out);
        }
    }
    if (next != types.size())
        return false;
    if (variadic) {
        if (written_any)
            append(out, ", ");
        append(out, "...");
    }
    return true;
}

/* the declaration of function f as written: its decl-specifier-seq, the
   ptr-operators before its name and its parameters-and-qualifiers (or a
   lambda's lambda-declarator); false when it has a trailing return type or
   is not found */
static bool written_signature(SemanticAnalysis &a, sema::Function f,
                              SyntaxElement &seq, OwnedBuffer &operators,
                              SyntaxElement &parameters,
                              SyntaxElement &trailing)
{
    const Entity &x = a.entity_table[f];
    sema::Scope closure = a.scope_at(x.enclosing);
    if (!closure.is_global() &&
        a.entity_table[closure].kind == Entity::Kind::ClassType &&
        a.entity_table[closure].details().lambda &&
        (a.entity_table[closure].details().call_operator == f ||
         (a.entity_table[f].instantiation &&
          a.index_of(a.specialized_template(f)) ==
              a.entity_table[closure].details().call_operator))) {
        SyntaxRef l = a.entity_table[closure].details().lambda;
        for (SyntaxElement d : l.elements())
            if (d.is(SyntaxKind::LambdaDeclarator)) {
                for (SyntaxElement part : d.elements())
                    if (part.is(SyntaxKind::TrailingReturnType))
                        trailing = part;
                parameters = d;
            }
        return true;
    }
    if (!x.first_declaration)
        return false;
    SyntaxElement n = a.entity_table.declaration(x.first_declaration).node;
    if (n.is(SyntaxKind::TemplateDeclaration)) {
        SyntaxRef declared = n;
        for (SyntaxElement part : n.elements())
            if (part.is(SyntaxKind::FunctionDefinition) ||
                part.is(SyntaxKind::MemberDeclaration) ||
                part.is(SyntaxKind::SimpleDeclaration))
                declared = part;
        n = declared;
    }
    SyntaxElement declarator;
    for (SyntaxElement c : n.elements()) {
        if (c.is(SyntaxKind::DeclSpecifierSeq))
            seq = c;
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
            while (d.is_node() &&
                   (d.is(SyntaxKind::MemberDeclaratorList) ||
                    d.is(SyntaxKind::MemberDeclarator) ||
                    d.is(SyntaxKind::InitDeclaratorList) ||
                    d.is(SyntaxKind::InitDeclarator)) &&
                   d.size())
                d = first_element(d.elements());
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
                trailing = part;
            else if (part.is(SyntaxKind::PtrDeclarator) ||
                     part.is(SyntaxKind::NoptrDeclarator))
                inner = part;
        }
        if (!inner)
            return false;
        declarator = inner;
    }
    while (declarator.is(SyntaxKind::PtrDeclarator)) {
        uint32_t last = declarator.size() - 1;
        for (SyntaxElement part : declarator.elements()) {
            if (!last)
                break;
            last--;
            if (!part.is(SyntaxKind::PtrOperator))
                return false;
            join_element(a, part, operators);
        }
        declarator = last_element(declarator.elements());
    }
    if (!declarator.is(SyntaxKind::NoptrDeclarator))
        return false;
    for (SyntaxElement c : declarator.elements()) {
        if (c.is(SyntaxKind::TrailingReturnType))
            trailing = c;
        /* a function returning a pointer to function, (*f(int))(char) */
        if (c.is_token() && spelled_token(a, c.token(), "("))
            return false;
        if (c.is(SyntaxKind::ParametersAndQualifiers)) {
            for (SyntaxElement part : c.elements())
                if (part.is(SyntaxKind::TrailingReturnType))
                    trailing = part;
            parameters = c;
        }
    }
    return static_cast<bool>(parameters);
}

/* the tokens [first, end) name a template parameter of f or of a class
   specialization around it, or a parameter of f of a type that does */
static bool names_template_parameter(SemanticAnalysis &a, TokenIndex first,
                                     TokenIndex end, SyntaxElement parameters,
                                     sema::Function f)
{
    for (TokenIndex t = first; t < end; t++) {
        const uint32_t name = a.token_identifier(t);
        if (!name)
            continue;
        for (sema::Scope e = a.scope_at(f); !e.is_global(); e = e.parent()) {
            if (!a.entity_table[e].instantiation || !a.specialized_template(e))
                continue;
            const sema::Declared of = a.specialized_template(e).value();
            const uint32_t count =
                a.specialization_argument_count(e.declared());
            for (uint32_t i = 0; i < count; i++)
                if (a.template_parameter_name(of, i) == name)
                    return true;
        }
        if (!parameters)
            continue;
        for (SyntaxElement p : parameters.elements()) {
            if (!p.is(SyntaxKind::ParameterDeclaration))
                continue;
            for (TokenIndex k = p.first_token() + 1; k < p.end_token(); k++)
                if (a.token_identifier(k) == name &&
                    names_template_parameter(a, p.first_token(), k,
                                             SyntaxElement(), f))
                    return true;
        }
    }
    return false;
}

/* [impl.clang] the return type of a specialization f, or of a member of
   one, whose specifiers are seq with no ptr-operator: as written, but a
   decltype alone is the type it denotes, "<dependent type>" when it depends
   on a template parameter.  False for a type not followed */
static bool written_return(SemanticAnalysis &a, SyntaxElement seq,
                           SyntaxElement parameters, sema::Function f,
                           OwnedBuffer &result)
{
    OwnedArray<SyntaxElement> specifiers;
    listed_elements(seq, specifiers);
    TokenIndex first = {}, end = {};
    for (SyntaxElement c : specifiers) {
        TokenIndex t = {};
        if (c.is_token())
            t = c.token();
        else
            t = c.first_token();
        if (spelled_token(a, t, "const") || spelled_token(a, t, "volatile"))
            return written_base(a, seq, f, result);
        if (!first && spelled_token(a, t, "decltype") &&
            !spelled_token(a, t + 2, "auto")) {
            first = t;
            if (seq.is_token())
                end = t + 1;
            else
                end = seq.end_token();
        }
    }
    if (!first)
        return written_base(a, seq, f, result);
    if (names_template_parameter(a, first, end, parameters, f)) {
        append(result, "<dependent type>");
        return true;
    }
    /* (another name may be a member of the current instantiation) */
    for (TokenIndex t = first; t < end; t++)
        if (a.token_identifier(t) || spelled_token(a, t, "this"))
            return false;
    OwnedBuffer none;
    spell_type(a, a.type_table[a.entity_table[f].type.unqualified()].operand,
               none, result);
    return true;
}

/* ... and one with a trailing-return-type, whose ptr-operators go to
   operators: "const F *", "typename I<F>::t" */
static bool written_trailing(SemanticAnalysis &a, SyntaxElement trailing,
                             SyntaxElement parameters, sema::Function f,
                             OwnedBuffer &operators, OwnedBuffer &result)
{
    SyntaxElement seq = last_element(trailing.elements());
    SyntaxElement declarator;
    if (seq.is(SyntaxKind::TypeId)) {
        const SyntaxElement type_id = seq;
        seq = {};
        for (SyntaxElement part : type_id.elements())
            if (!seq)
                seq = part;
            else
                declarator = part;
    }
    if (!declarator)
        return written_return(a, seq, parameters, f, result);
    bool array = false;
    return written_declarator(a, declarator, f, operators, true, array) &&
           !array && written_base(a, seq, f, result);
}

/* the scope f is declared in, as the prefix of its qualified name: no
   inline namespace, classes with their arguments, a lambda's closure as
   "(lambda)" after its function, "f(int)" */
static bool function_prefix(SemanticAnalysis &a, sema::Scope e,
                            OwnedBuffer &out)
{
    for (; !e.is_global(); e = a.entity_table[e].enclosing) {
        const Entity &x = a.entity_table[e];
        if (x.kind == Entity::Kind::Function) {
            if (!function_prefix(a, x.enclosing, out))
                return false;
            const sema::Function function = a.function_of(e);
            unqualified_function_name(a, function, out);
            SyntaxElement seq, parameters, trailing;
            OwnedBuffer operators;
            if (!written_signature(a, function, seq, operators, parameters,
                                   trailing))
                return false;
            OwnedBuffer list;
            if (!enclosing_parameters(a, parameters, function, list))
                return false;
            append(out, "(");
            common::buffer_append(out.get(), list.data(), list.size());
            append(out, ")::");
            return true;
        }
        if (x.kind != Entity::Kind::NamespaceEntity &&
            x.kind != Entity::Kind::ClassType)
            continue;
        if (x.inline_)
            continue;
        if (!function_prefix(a, x.enclosing, out))
            return false;
        if (x.name)
            append_identifier(a, x.name, out);
        else if (x.details().lambda)
            append(out, "(lambda)");
        else if (x.kind == Entity::Kind::ClassType) {
            if (a.entity_table[e].union_)
                append(out, "(unnamed union)");
            else
                append(out, "(unnamed struct)");
        } else
            append(out, "(anonymous namespace)");
        if (x.kind == Entity::Kind::ClassType && x.instantiation &&
            a.specialized_template(e)) {
            append(out, "<");
            spell_arguments(a, e.to_class(), out);
            append(out, ">");
        }
        append(out, "::");
        return true;
    }
    return true;
}

static bool pretty_function(SemanticAnalysis &a, sema::Function f,
                            OwnedBuffer &out)
{
    /* (a copy: the types analysed below may add entities, and move the
       table) */
    const Entity x = a.entity_table[f];
    if (!x.nonstatic_member && x.kind == Entity::Kind::Function &&
        !x.enclosing.is_global() &&
        a.entity_table[x.enclosing].kind == Entity::Kind::ClassType)
        append(out, "static ");
    if (x.virtual_)
        append(out, "virtual ");
    SyntaxElement seq, parameters, trailing;
    OwnedBuffer operators;
    bool implicit_default_ctor =
        x.implicit && x.special == Entity::SpecialMember::Constructor &&
        !a.type_table[x.type.unqualified()].parameter_count;
    if (!implicit_default_ctor &&
        !written_signature(a, f, seq, operators, parameters, trailing))
        return false;
    /* a trailing return type: clang prints the type it denotes (int for
       -> decltype(42)); of a template's specialization or a member of a
       class template's, the type as written (written_trailing) */
    sema::Scope closure = a.scope_at(x.enclosing);
    bool lambda_call =
        !closure.is_global() &&
        a.entity_table[closure].kind == Entity::Kind::ClassType &&
        a.entity_table[closure].details().lambda &&
        (a.entity_table[closure].details().call_operator == f ||
         (x.instantiation &&
          a.index_of(a.specialized_template(f)) ==
              a.entity_table[closure].details().call_operator));
    /* [impl.clang] a lambda's call operator prints as one without a trailing
       return type ("auto C<int>::(lambda)::operator()(int) const [T =
       int]") */
    if (lambda_call)
        trailing = {};
    bool specialization = false;
    for (sema::Scope e = a.scope_at(f); !e.is_global(); e = e.parent())
        if (a.entity_table[e].instantiation &&
            (a.entity_table[e].kind == Entity::Kind::ClassType ||
             a.entity_table[e].kind == Entity::Kind::Function))
            specialization = true;
    OwnedBuffer name;
    if (!function_prefix(a, x.enclosing, name))
        return false;
    unqualified_function_name(a, f, name);
    OwnedBuffer list;
    Optional<GenericLambda> lambda;
    if (lambda_call)
        lambda = innermost_generic_lambda(a, f);
    if (lambda) {
        if (parameters && !enclosing_parameters(a, parameters, f, list, lambda))
            return false;
    } else if (!implicit_default_ctor &&
               !written_parameters(a, parameters, f, list)) {
        return false;
    }
    append(name, "(");
    common::buffer_append(name.get(), list.data(), list.size());
    append(name, ")");
    if (x.member_cv.has(cv_const))
        append(name, " const");
    if (x.member_cv.has(cv_volatile))
        append(name, " volatile");
    if (x.member_ref == RefQualifier::Lvalue)
        append(name, " &");
    if (x.member_ref == RefQualifier::Rvalue)
        append(name, " &&");
    /* the return type: none for a constructor or destructor; a conversion
       function's is its target; a lambda's call operator's is auto */
    if (x.special == Entity::SpecialMember::None) {
        OwnedBuffer result;
        if (specialization && trailing) {
            if (!written_trailing(a, trailing, parameters, f, operators,
                                  result))
                return false;
        } else if (x.conversion_function || trailing) {
            OwnedBuffer none;
            spell_type(a, a.type_table[x.type.unqualified()].operand, none,
                       result);
        } else if (!seq) {
            append(result, "auto");
        } else if (specialization && !operators.size()) {
            if (!written_return(a, seq, parameters, f, result))
                return false;
        } else if (!written_base(a, seq, f, result)) {
            return false;
        }
        if (operators.size()) {
            append(result, " ");
            common::buffer_append(result.get(), operators.data(),
                                  operators.size());
        } else {
            append(result, " ");
        }
        common::buffer_append(out.get(), result.data(), result.size());
    }
    common::buffer_append(out.get(), name.data(), name.size());
    /* the template arguments of f and of the class specializations around it
       (a function's stand in its parameters: enclosing_parameters), outermost
       first */
    OwnedArray<sema::Declared> chain;
    sema::Declared e = f;
    for (;;) {
        const Entity &y = a.entity_table[e];
        if (y.instantiation &&
            (e == f || (y.kind == Entity::Kind::ClassType &&
                        !a.is_explicit_specialization(a.class_of(e)))) &&
            a.specialized_template(e))
            chain.append(e);
        if (y.enclosing.is_global())
            break;
        e = y.enclosing.declared();
    }
    bool any = false;
    for (size_t i = chain.size(); i-- > 0;)
        spell_bindings(a, a.specialized_template(chain[i]).value(), chain[i],
                       any, out, parameters);
    if (any)
        append(out, "]");
    return true;
}

bool SemanticAnalysis::note_preferred_names(sema::TemplateName t,
                                            TokenIndex first, TokenIndex end)
{
    OwnedArray<PreferredName> found_names;
    for (TokenIndex i = first; i + 2 < end; i++) {
        if (!spelled_token(*this, i, "__preferred_name__") &&
            !spelled_token(*this, i, "preferred_name"))
            continue;
        if (!spelled_token(*this, i + 1, "("))
            return false;
        TokenIndex k = i + 2;
        Optional<sema::Declared> found;
        TokenIndex close = 0;
        /* N or ns::N, then ) */
        if (tokens[k].kind != TokenKind::Identifier)
            return false;
        if (k + 3 < end && spelled_token(*this, k + 1, "::") &&
            tokens[k + 2].kind == TokenKind::Identifier) {
            Optional<sema::Declared> scope =
                lookup_unqualified(tokens.identifier(k), LookupFilter::Any)
                    .entity;
            if (!scope || !is_namespace(scope))
                return false;
            found =
                lookup_qualified(scope_at(index_of(scope)),
                                 tokens.identifier(k + 2), LookupFilter::Any)
                    .entity;
            close = k + 3;
        } else {
            found = lookup_unqualified(tokens.identifier(k), LookupFilter::Any)
                        .entity;
            close = k + 1;
        }
        if (close >= end || !spelled_token(*this, close, ")"))
            return false;
        /* clang: "argument ... is not a typedef for a specialization of"
           the template (cv-qualified, another type) */
        if (!found ||
            entity_table[found.value()].kind != Entity::Kind::TypedefName)
            return false;
        QualifiedType named = entity_table[found.value()].type;
        const Type &r = type_table[named.unqualified()];
        if (named.cv() || r.kind != Type::Kind::ClassType ||
            !entity_table[r.entity].instantiation ||
            specialized_template(r.entity) != t)
            return false;
        PreferredName p;
        p.template_entity = t;
        p.name = index_of(found);
        found_names.append(p);
        i = close;
    }
    for (const PreferredName &p : found_names)
        preferred_names.append(p);
    return !found_names.empty();
}

Optional<sema::Declared>
SemanticAnalysis::function_around_block(Optional<sema::Function> f) const
{
    /* (a nested block's record follows the one around it, so one walk
       from the end reaches the function) */
    if (!f)
        return {};
    Optional<sema::Declared> at = declared_or_none(index_of(f));
    for (uint32_t i = block_functions.size(); i > 0; i--)
        if (block_functions[i - 1].call == index_of(at))
            at = declared_or_none(block_functions[i - 1].outer);
    if (index_of(at) == index_of(f))
        return {};
    return at;
}

bool SemanticAnalysis::predefined_name_text(Optional<sema::Function> f,
                                            PredefinedNameForm form,
                                            OwnedBuffer &out,
                                            TokenIndex at) const
{
    if (form == PredefinedNameForm::RawLiteral) {
        /* [lex.ext]/3: "let str be the literal without its ud-suffix" */
        const Token &k = tokens[at];
        OwnedBuffer spelling;
        tokens.spelling(at, spelling.get());
        uint32_t end = tokens.files.value_of(k).ud_suffix_offset;
        if (!end || end >= spelling.size())
            return false;
        common::buffer_append(out.get(), spelling.data(), end);
        return true;
    }
    if (!f)
        return true;
    /* [ext.clang] blocks: clang's name in a block is the function's around it,
       then "_block_invoke" */
    if (Optional<sema::Declared> outer = function_around_block(f)) {
        if (!predefined_name_text(function_or_none(index_of(outer)), form, out,
                                  at))
            return false;
        common::buffer_append(out.get(), "_block_invoke", 13);
        return true;
    }
    if (form == PredefinedNameForm::Pretty) {
        for (const PrettyText &p : pretty_texts)
            if (p.function == index_of(f)) {
                common::buffer_append(
                    out.get(), pretty_characters.data() + p.first, p.length);
                return true;
            }
        return false;
    }
    unqualified_function_name(lazy(), f.value(), out);
    return true;
}

void SemanticAnalysis::spell_type_name(QualifiedType t, OwnedBuffer &out)
{
    OwnedBuffer none;
    spell_type(*this, t, none, out);
}

void SemanticAnalysis::spell_name(uint32_t name, OwnedBuffer &out)
{
    append_identifier(*this, name, out);
}

/* the characters of __PRETTY_FUNCTION__ in f, kept for the lowering
   (predefined_name_text); false when they are not clang's */
bool SemanticAnalysis::keep_pretty_function(sema::Function f)
{
    for (const PrettyText &p : pretty_texts)
        if (p.function == f)
            return true;
    OwnedBuffer text;
    size_t unsupported_before = unsupported.size();
    bool made = false;
    /* (parameters that cannot be spelled with the arguments of the templates
       around them are printed as they are written, not refused) */
    for (bool as_written : {false, true}) {
        ScopedValue<bool> written(pretty_as_written, as_written);
        DiagnosticsSuppressedIf hush(diagnostics, true);
        pretty_sugar_lost = false;
        text.get()->n = 0;
        made = pretty_function(*this, f, text) && !pretty_sugar_lost;
        if (made)
            break;
    }
    unsupported.resize(unsupported_before);
    if (!made)
        return false;
    PrettyText p;
    p.function = function_of(f);
    p.first = static_cast<uint32_t>(pretty_characters.size());
    p.length = static_cast<uint32_t>(text.size());
    common::buffer_append(pretty_characters.get(), text.data(), text.size());
    pretty_texts.append(p);
    return true;
}

/* [temp.arg]/4 with [impl.clang]: the template arguments of class
   specialization c clang prints: those before the trailing ones that are
   the parameters' default template-arguments for the arguments before them
   (clang leaves out the arguments a default gave) */
uint32_t SemanticAnalysis::shown_template_arguments(sema::Class c)
{
    uint32_t count = specialization_argument_count(c);
    Optional<sema::Declared> t = specialized_template(c);
    /* (a template entity's record: function_templates' index plus one) */
    TemplateRef ct = entity_table[t].template_record;
    if (!ct || entity_table[c].kind != Entity::Kind::ClassType ||
        !function_templates[ct].is_class ||
        function_templates[ct].parameter_count != count)
        return count;
    /* (an explicit specialization's arguments are written, none taken
       from a default: clang prints them all, std::less<void>) */
    if (explicitly_specialized_class(c))
        return count;
    uint32_t shown = count;
    while (shown > 0) {
        OwnedArray<TemplateArgument> arguments;
        OwnedArray<bool> set;
        for (uint32_t i = 0; i < count; i++) {
            arguments.append(specialization_template_argument(c, i));
            set.append(i < shown - 1);
        }
        size_t unsupported_before = unsupported.size();
        AnalysisResult r{};
        {
            DiagnosticsSuppressedIf hush(diagnostics, true);
            r = default_template_arguments(SyntaxRef(), ct, arguments, set);
        }
        unsupported.resize(unsupported_before);
        if (r != AnalysisResult::WellFormed)
            break;
        bool same = true;
        for (uint32_t i = shown - 1; i < count && same; i++)
            same = arguments[i] == specialization_template_argument(c, i);
        if (!same)
            break;
        shown--;
    }
    return shown;
}

AnalysisResult SemanticAnalysis::predefined_name(TokenIndex t,
                                                 ExpressionMeaning &m)
{
    PredefinedNameForm form = PredefinedNameForm::Func;
    OwnedBuffer spelling;
    tokens.spelling(t, spelling.get());
    if (spelling.size() == 11)
        return not_supported_because(current_declaration, "ext.clang",
                                     "__FUNCSIG__");
    if (spelling.size() == 12)
        form = PredefinedNameForm::Function;
    if (spelling.size() == 19)
        form = PredefinedNameForm::Pretty;
    const Optional<sema::Function> f = function_state.function;
    Optional<sema::Function> named = f;
    if (Optional<sema::Declared> outer = function_around_block(f))
        named = function_or_none(index_of(outer));
    if (f && form == PredefinedNameForm::Pretty &&
        !keep_pretty_function(named.value()))
        return not_supported_because(current_declaration, "ext.clang",
                                     "__PRETTY_FUNCTION__ in a function whose "
                                     "printed name cannot be formed");
    OwnedBuffer text;
    if (!predefined_name_text(f, form, text, t))
        return not_supported_because(
            current_declaration, "ext.clang",
            "a predefined function name whose text is not available");
    QualifiedType element = QualifiedType::make(
        type_table.fundamental(FundamentalType::Char), cv_const);
    m = ExpressionMeaning();
    m.type = QualifiedType::make(
        type_table.array_of(element, static_cast<uint64_t>(text.size()) + 1),
        cv_none);
    m.category = ValueCategory::Lvalue;
    m.evaluation = Constness::Unknown;
    m.node = expression_node(SemanticNode::Kind::PredefinedName, m, t, 0,
                             index_of(f), static_cast<uint8_t>(form));
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
