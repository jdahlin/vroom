/*
 * macro-replacement.cpp: [cpp.replace] Macro replacement: definitions, the
 * identifiers that name them ([cpp.replace]/8: "There is one name space for
 * macro names"), and the invocations of function-like macros.  Also
 * [cpp.scope] (#undef), too small for a file of its own.
 *
 *     control-line:
 *         '# define' identifier replacement-list new-line
 *         '# define' identifier lparen identifier-list_opt ')' replacement-list new-line
 *         '# define' identifier lparen '... )' replacement-list new-line
 *         '# define' identifier lparen identifier-list ', ... )' replacement-list new-line
 *         '# undef' identifier new-line
 *
 *     lparen:
 *         a '(' character not immediately preceded by white-space
 *
 * [impl.clang] Which diagnostics a malformed definition gets is clang's
 * choice (its PPDirectives.cpp).  [ext:gnu_named_variadic_macro] (GCC
 * manual 6.21, Variadic Macros):
 *
 *     control-line:
 *         # define identifier lparen identifier ... ) replacement-list new-line
 *         # define identifier lparen identifier-list , identifier ... ) replacement-list new-line
 */
#include <array>
#include <stdio.h>

#include "../cplusplus-internal.h"
#include "common/hash.h"
#include "common/span.h"

namespace cplusplus
{

/* ---- identifiers ------------------------------------------------------ */

uint32_t hash_spelling(const char *s, size_t n)
{
    /* (eight bytes at a time: most identifiers are a load or two) */
    return common::hash_bytes(s, n);
}

uint32_t IdentifierTable::intern(const char *s, size_t n)
{
    uint32_t h = hash_spelling(s, n);
    if (slots.size() < 2 * entries.size() + 16) {
        /* grow the table to keep it at most half full */
        size_t size = 1024;
        if (!slots.empty())
            size = slots.size() * 2;
        slots.resize(size);
        memset(slots.data(), 0, size * sizeof(uint32_t));
        for (uint32_t i = 0; i < entries.size(); i++) {
            size_t k = entries[i].hash & (size - 1);
            while (slots[k])
                k = (k + 1) & (size - 1);
            slots[k] = i + 1;
        }
    }
    size_t mask = slots.size() - 1;
    for (size_t k = h & mask;; k = (k + 1) & mask) {
        uint32_t slot = slots[k];
        if (!slot) {
            Entry e{};
            e.spelling_offset = spellings.size();
            e.length = static_cast<uint32_t>(n);
            e.hash = h;
            memcpy(spellings.extend(n + 1), s, n);
            spellings[spellings.size() - 1] = 0;
            entries.append(e);
            slots[k] = entries.size();
            return entries.size() - 1;
        }
        const Entry &e = entries[slot - 1];
        if (e.hash == h && e.length == n &&
            !memcmp(spellings.data() + e.spelling_offset, s, n))
            return slot - 1;
    }
}

uint32_t Preprocessor::identifier(const char *s, size_t n)
{
    uint32_t id = files.identifiers.intern(s, n);

    while (identifier_states.size() <= id)
        identifier_states.append(IdentifierState{});
    return id;
}

namespace
{

void append_utf8(common::Buffer *out, uint32_t c)
{
    std::array<unsigned char, 4> b;
    size_t n = 0;
    if (c < 0x80)
        b[0] = static_cast<unsigned char>(c), n = 1;
    else if (c < 0x800)
        b[0] = static_cast<unsigned char>(0xC0 | c >> 6),
        b[1] = static_cast<unsigned char>(0x80 | (c & 0x3F)), n = 2;
    else if (c < 0x10000)
        b[0] = static_cast<unsigned char>(0xE0 | c >> 12),
        b[1] = static_cast<unsigned char>(0x80 | (c >> 6 & 0x3F)),
        b[2] = static_cast<unsigned char>(0x80 | (c & 0x3F)), n = 3;
    else
        b[0] = static_cast<unsigned char>(0xF0 | c >> 18),
        b[1] = static_cast<unsigned char>(0x80 | (c >> 12 & 0x3F)),
        b[2] = static_cast<unsigned char>(0x80 | (c >> 6 & 0x3F)),
        b[3] = static_cast<unsigned char>(0x80 | (c & 0x3F)), n = 4;
    common::buffer_append(out, b.data(), n);
}

/* the value of a hexadecimal digit */
uint32_t hexadecimal_value(char c)
{
    if (is_digit(static_cast<unsigned char>(c)))
        return static_cast<uint32_t>(c - '0');
    return static_cast<uint32_t>((c | 32) - 'a' + 10);
}

/* the code point of the universal-character-name at s[i] ('\' 'u' or 'U'
   or 'N'), and its length; 0 if there is none */
size_t universal_character_name(const char *s, size_t n, size_t i, uint32_t *c)
{
    if (i + 1 >= n || s[i] != '\\')
        return 0;
    char kind = s[i + 1];
    size_t j = i + 2;
    uint32_t v = 0;
    if ((kind == 'u' || kind == 'N') && j < n && s[j] == '{') {
        size_t close = j + 1;
        while (close < n && s[close] != '}')
            close++;
        if (close >= n)
            return 0;
        if (kind == 'N')
            v = code_point_of_unicode_name(s + j + 1, close - j - 1);
        else
            for (size_t k = j + 1; k < close; k++) {
                if (!is_hexadecimal_digit(static_cast<unsigned char>(s[k])))
                    return 0;
                v = v * 16 + hexadecimal_value(s[k]);
            }
        *c = v;
        if (!v)
            return 0;
        return close + 1 - i;
    }
    size_t digits = 0;
    if (kind == 'u')
        digits = 4;
    else if (kind == 'U')
        digits = 8;
    if (!digits || j + digits > n)
        return 0;
    for (size_t k = j; k < j + digits; k++) {
        if (!is_hexadecimal_digit(static_cast<unsigned char>(s[k])))
            return 0;
        v = v * 16 + hexadecimal_value(s[k]);
    }
    *c = v;
    return 2 + digits;
}

} // namespace

/* [lex.charset]/2: a universal-character-name designates the character
   whose code point it gives, so ü and the character itself spell one
   identifier: the table keys on its UTF-8 */
uint32_t IdentifierTable::intern_written(const char *s, size_t n)
{
    if (!memchr(s, '\\', n))
        return intern(s, n);
    OwnedBuffer canonical;
    for (size_t i = 0; i < n;) {
        uint32_t c = 0;
        size_t length = universal_character_name(s, n, i, &c);
        if (length) {
            append_utf8(canonical.get(), c);
            i += length;
        } else
            common::buffer_append(canonical.get(), s + i++, 1);
    }
    return intern(canonical.data(), canonical.size());
}

uint32_t Preprocessor::identifier(const PreprocessingToken &t)
{
    if (t.identifier)
        return t.identifier - 1;
    spelling_buffer.clear();
    files.spelling(t, spelling_buffer.get());
    uint32_t id = files.identifiers.intern_written(spelling_buffer.data(),
                                                   spelling_buffer.size());

    while (identifiers.size() <= id)
        identifiers.append({.macro = -1, .poisoned = false});
    return id;
}

/* [impl.clang] an identifier as clang prints one in a message: 'name' */
DiagnosticMessage &Preprocessor::quoted(DiagnosticMessage &m,
                                        const PreprocessingToken &t)
{
    OwnedBuffer s;
    common::buffer_append(s.get(), "'", 1);
    files.spelling(t, s.get());
    common::buffer_append(s.get(), "'", 1);
    return m.text(s.data(), s.size());
}

/* ---- [cpp.replace]/8: the macro name ----------------------------------- */

/*
 * The identifier after #define or #undef, or nullptr-like false if it
 * cannot be a macro name: [cpp.replace]'s footnote 2 "An alternative token
 * is not an identifier ... Therefore it is not possible to define a macro
 * whose name is the same as that of an alternative token";
 * [cpp.predefined]/4 makes defining "defined" undefined behavior, an error
 * in clang ([impl.clang]).
 */
bool Preprocessor::check_macro_name(const PreprocessingToken &name,
                                    bool definition)
{
    if (is_end(name)) {
        diagnostics.issue(DiagnosticId::ErrPpMissingMacroName, name.location);
        return false;
    }
    if (!is_identifier(name)) {
        diagnostics.issue(DiagnosticId::ErrPpMacroNotIdentifier, name.location);
        return false;
    }
    OwnedBuffer s;
    files.spelling(name, s.get());
    int k = lookup_keyword(behavior, s.data(), s.size());
    PreprocessingOpOrPunc op{};
    if (k >= 0 && keyword_is_alternative_representation(k, &op) &&
        !behavior.microsoft_compatibility) {
        char aka[8];
        snprintf(aka, sizeof aka, "'%s'",
                 preprocessing_op_or_punc_spelling(op));
        DiagnosticId id = DiagnosticId::ErrPpOperatorUsedAsMacroName;
        if (behavior.has(Extension::MicrosoftOperatorNameMacros))
            id = DiagnosticId::ExtPpOperatorUsedAsMacroName;
        quoted(diagnostics.issue(id, name.location), name) << aka;
        if (!behavior.has(Extension::MicrosoftOperatorNameMacros))
            return false; /* [ext.microsoft] otherwise */
    }
    if (s.size() == 7 && !memcmp(s.data(), "defined", 7)) {
        diagnostics.issue(DiagnosticId::ErrDefinedMacroName, name.location);
        return false;
    }
    (void)definition;
    return true;
}

/* [cpp.predefined]/4: "If any of the pre-defined macro names in this
   subclause, or the identifier defined, is the subject of a #define or a
   #undef preprocessing directive, the behavior is undefined": [impl.clang] clang warns
   for its dynamic macros, and for __STDC*, __cplusplus and __cpp* from its
   predefined macros */
bool Preprocessor::is_language_defined(const MacroDefinition &m) const
{
    if (m.dynamic != DynamicMacro::None)
        return true;
    if (!m.predefined)
        return false;
    size_t n = 0;
    const char *s = files.identifiers.spelling(m.name, &n);
    return (n >= 6 && !memcmp(s, "__STDC", 6)) ||
           (n == 11 && !memcmp(s, "__cplusplus", 11)) ||
           (n >= 5 && !memcmp(s, "__cpp", 5));
}

/*
 * [cpp.replace]/1: "Two replacement lists are identical if and only if the
 * preprocessing tokens in both have the same number, ordering, spelling,
 * and white-space separation, where all white-space separations are
 * considered identical."  /2: a function-like redefinition also needs "the
 * same number and spelling of parameters".
 */
bool Preprocessor::identical_definitions(const MacroDefinition &a,
                                         const MacroDefinition &b) const
{
    if (a.function_like != b.function_like || a.variadic != b.variadic ||
        a.parameter_count != b.parameter_count || a.length != b.length)
        return false;
    for (uint32_t i = 0; i < a.parameter_count; i++)
        if (parameters[a.first_parameter + i] !=
            parameters[b.first_parameter + i])
            return false;
    OwnedBuffer x, y;
    for (uint32_t i = 0; i < a.length; i++) {
        const ReplacementElement &p = elements[a.first_element + i];
        const ReplacementElement &q = elements[b.first_element + i];
        if (i && (p.token.after_white_space || p.token.at_start_of_line) !=
                     (q.token.after_white_space || q.token.at_start_of_line))
            return false;
        x.clear();
        y.clear();
        files.spelling(p.token, x.get());
        files.spelling(q.token, y.get());
        if (x.size() != y.size() || memcmp(x.data(), y.data(), x.size()))
            return false;
    }
    return true;
}

/* the definition replacing a name's current one, or its first */
int32_t Preprocessor::add_definition(const MacroDefinition &m)
{
    macros.append(m);
    int32_t index = static_cast<int32_t>(macros.size()) - 1;
    identifier_states[m.name].macro = index;
    definition_order.append(index);
    return index;
}

/*
 * [cpp.replace]/10 and /12: "A preprocessing directive of the form # define
 * identifier replacement-list new-line defines an object-like macro"; with
 * an lparen and an identifier-list, a function-like macro.
 */
void Preprocessor::directive_define(const PreprocessingToken &directive)
{
    (void)directive;
    PreprocessingToken name = directive_token();
    if (!check_macro_name(name, true)) {
        skip_rest_of_directive();
        return;
    }
    MacroDefinition m;
    m.name = identifier(name);
    m.location = name.location;
    m.predefined = inclusions.back().file->index == predefines_file;
    OwnedArray<uint32_t> names;

    PreprocessingToken t = directive_token();
    if (is_end(t)) {
    } else if (is_operator(t, PreprocessingOpOrPunc::LeftParenthesis) &&
               !t.after_white_space) {
        m.function_like = true;
        if (!parameter_list(m, names)) {
            skip_rest_of_directive();
            return;
        }
        t = directive_token();
    } else if (!t.after_white_space) {
        /* [cpp.replace]/4: "There shall be white-space between the
           identifier and the replacement list in the definition of an
           object-like macro." */
        if (behavior.has(LanguageFeature::VariadicMacros))
            diagnostics.issue(
                DiagnosticId::ExtC99WhitespaceRequiredAfterMacroName,
                t.location);
        else if (t.kind == PreprocessingTokenKind::OtherCharacter ||
                 is_operator(t, PreprocessingOpOrPunc::At))
            diagnostics.issue(DiagnosticId::ExtMissingWhitespaceAfterMacroName,
                              t.location);
        else
            diagnostics.issue(DiagnosticId::WarnMissingWhitespaceAfterMacroName,
                              t.location);
    }

    /* [cpp.replace]/8: "Any white-space characters preceding or following
       the replacement list of preprocessing tokens are not considered part
       of the replacement list" */
    m.first_element = elements.size();
    uint32_t va_args = identifier("__VA_ARGS__", 11),
             va_opt = identifier("__VA_OPT__", 10);
    int va_opt_depth = -1; /* parentheses inside __VA_OPT__ ( ... ) */
    size_t va_opt_start = 0;
    bool first = true;
    /* which parameter an identifier names: its index, -1 for none */
    auto parameter_named = [&](uint32_t id) {
        int32_t found = -1;
        for (uint32_t i = 0; i < names.size(); i++)
            if (names[i] == id)
                found = static_cast<int32_t>(i);
        return found;
    };
    for (; !is_end(t); t = directive_token(), first = false) {
        ReplacementElement e{.token = t, .parameter = -1};
        if (first)
            e.token.after_white_space = false;
        e.token.at_start_of_line = false;
        if (is_identifier(t)) {
            uint32_t id = identifier(t);
            /* (each expansion's copy keeps the number) */
            e.token.identifier = id + 1;
            e.parameter = parameter_named(id);
            /* [cpp.replace]/6: "The identifiers __VA_ARGS__ and __VA_OPT__
               shall occur only in the replacement-list of a function-like
               macro that uses the ellipsis notation in the parameters" */
            if (id == va_args && (!m.variadic || m.named_variadic))
                diagnostics.issue(DiagnosticId::ExtPpBadVaargsUse, t.location);
            if (id == va_opt && m.variadic && !m.named_variadic) {
                if (va_opt_depth >= 0) {
                    diagnostics.issue(DiagnosticId::ErrPpVaoptNestedUse,
                                      t.location);
                    skip_rest_of_directive();
                    return;
                }
                elements.append(e);
                t = directive_token();
                if (!is_operator(t, PreprocessingOpOrPunc::LeftParenthesis)) {
                    diagnostics.issue(
                        DiagnosticId::ErrPpMissingLparenInVaoptUse, t.location);
                    elements.resize(m.first_element);
                    skip_rest_of_directive();
                    return;
                }
                e = {.token = t, .parameter = -1};
                e.token.at_start_of_line = false;
                elements.append(e);
                va_opt_depth = 0;
                va_opt_start = elements.size();
                continue;
            }
            if (id == va_opt)
                diagnostics.issue(DiagnosticId::ExtPpBadVaoptUse, t.location);
        }
        if (va_opt_depth >= 0) {
            /* [cpp.subst]/4: "its closing ) is determined by skipping
               intervening pairs of matching left and right parentheses" */
            if (is_operator(t, PreprocessingOpOrPunc::HashHash) &&
                elements.size() == va_opt_start) {
                diagnostics.issue(DiagnosticId::ErrVaoptPasteAtStart,
                                  t.location);
                elements.resize(m.first_element);
                skip_rest_of_directive();
                return;
            }
            if (is_operator(t, PreprocessingOpOrPunc::LeftParenthesis))
                va_opt_depth++;
            else if (is_operator(t, PreprocessingOpOrPunc::RightParenthesis) &&
                     va_opt_depth-- == 0) {
                if (elements.size() > va_opt_start &&
                    is_operator(elements[elements.size() - 1].token,
                                PreprocessingOpOrPunc::HashHash)) {
                    diagnostics.issue(DiagnosticId::ErrVaoptPasteAtEnd,
                                      t.location);
                    elements.resize(m.first_element);
                    skip_rest_of_directive();
                    return;
                }
                va_opt_depth = -1;
            }
        }
        /* [cpp.stringize]/1: "Each # preprocessing token in the replacement
           list for a function-like macro shall be followed by a parameter as
           the next preprocessing token in the replacement list." */
        if (m.function_like && is_operator(t, PreprocessingOpOrPunc::Hash)) {
            elements.append(e);
            t = directive_token();
            int32_t parameter = -1;
            bool is_va_opt = false;
            if (is_identifier(t)) {
                uint32_t id = identifier(t);
                parameter = parameter_named(id);
                is_va_opt = id == va_opt && m.variadic && !m.named_variadic;
            }
            if (parameter < 0 && !is_va_opt) {
                diagnostics.issue(DiagnosticId::ErrPpStringizeNotParameter,
                                  t.location)
                    << 0;
                elements.resize(m.first_element);
                skip_rest_of_directive();
                return;
            }
            if (is_va_opt) {
                /* the next iteration reads the __VA_OPT__ itself */
                elements.append({.token = t, .parameter = -1});
                elements[elements.size() - 1].token.at_start_of_line = false;
                t = directive_token();
                if (!is_operator(t, PreprocessingOpOrPunc::LeftParenthesis)) {
                    diagnostics.issue(
                        DiagnosticId::ErrPpMissingLparenInVaoptUse, t.location);
                    elements.resize(m.first_element);
                    skip_rest_of_directive();
                    return;
                }
                elements.append({.token = t, .parameter = -1});
                elements[elements.size() - 1].token.at_start_of_line = false;
                va_opt_depth = 0;
                va_opt_start = elements.size();
                continue;
            }
            e = {.token = t, .parameter = parameter};
            e.token.at_start_of_line = false;
        }
        elements.append(e);
    }
    if (va_opt_depth >= 0) {
        diagnostics.issue(DiagnosticId::ErrPpExpectedAfter, t.location)
            << "'__VA_OPT__'"
            << "')'";
        elements.resize(m.first_element);
        return;
    }
    m.length = (elements.size() - m.first_element);
    m.first_parameter = parameters.size();
    m.parameter_count = names.size();
    for (uint32_t id : names)
        parameters.append(id);

    /* [cpp.concat]/1: "A ## preprocessing token shall not occur at the
       beginning or at the end of a replacement list for either form of
       macro definition." */
    if (m.length) {
        const ReplacementElement &a = elements[m.first_element];
        const ReplacementElement &z = elements[m.first_element + m.length - 1];
        if (is_operator(a.token, PreprocessingOpOrPunc::HashHash)) {
            diagnostics.issue(DiagnosticId::ErrPasteAtStart, a.token.location);
            elements.resize(m.first_element);
            return;
        }
        if (is_operator(z.token, PreprocessingOpOrPunc::HashHash)) {
            diagnostics.issue(DiagnosticId::ErrPasteAtEnd, z.token.location);
            elements.resize(m.first_element);
            return;
        }
    }

    /* [cpp.replace]/2: "An identifier currently defined as an object-like
       macro (see below) may be redefined by another #define preprocessing
       directive provided that the second definition is an object-like macro
       definition and the two replacement lists are identical, otherwise the
       program is ill-formed": [impl.clang] clang warns */
    int32_t previous = identifier_states[m.name].macro;
    if (previous >= 0 && !system_header_at(name.location) && !m.predefined) {
        const MacroDefinition &old = macros[static_cast<size_t>(previous)];
        if (is_language_defined(old))
            diagnostics.issue(DiagnosticId::ExtPpRedefBuiltinMacro,
                              name.location);
        /* [impl.clang] the other predefined macros may be redefined
           without a warning */
        else if (!old.predefined && !identical_definitions(m, old)) {
            quoted(
                diagnostics.issue(DiagnosticId::ExtPpMacroRedef, name.location),
                name);
            diagnostics.issue(DiagnosticId::NotePreviousDefinition,
                              old.location);
        }
    }
    if (previous >= 0)
        warn_unused_macro(previous);
    int32_t index = add_definition(m);
    /* clang's -Wunused-macros: a macro of the main file, as the severity is
       where it is defined */
    if (inclusions.size() == 1 && !m.predefined &&
        inclusions.back().file == main_file) {
        DiagnosticSeverity s =
            diagnostics.severity_now(DiagnosticId::PpMacroNotUsed);
        if (s != DiagnosticSeverity::Ignored)
            unused_candidates.append({.macro = index, .severity = s});
    }
}

/* the warning of a macro defined and never used, when its definition
   ends (#undef, a redefinition, the end of the main file) */
void Preprocessor::warn_unused_macro(int32_t macro)
{
    for (size_t i = 0; i < unused_candidates.size(); i++)
        if (unused_candidates[i].macro == macro) {
            if (!macros[static_cast<size_t>(macro)].used)
                diagnostics.issue_as(
                    DiagnosticId::PpMacroNotUsed,
                    macros[static_cast<size_t>(macro)].location,
                    unused_candidates[i].severity);
            unused_candidates[i] = unused_candidates.back();
            unused_candidates.resize(unused_candidates.size() - 1);
            return;
        }
}

void Preprocessor::warn_unused_macros()
{
    while (!unused_candidates.empty())
        warn_unused_macro(unused_candidates[0].macro);
}

/*
 *     identifier-list:
 *         identifier
 *         identifier-list ',' identifier
 *
 * after the lparen; [cpp.replace]/7: "A parameter identifier in a
 * function-like macro shall be uniquely declared within its scope."
 */
bool Preprocessor::parameter_list(MacroDefinition &m,
                                  OwnedArray<uint32_t> &names)
{
    for (;;) {
        PreprocessingToken t = directive_token();
        if (is_operator(t, PreprocessingOpOrPunc::RightParenthesis)) {
            if (names.empty())
                return true;
            diagnostics.issue(DiagnosticId::ErrPpExpectedIdentInArgList,
                              t.location);
            return false;
        }
        if (is_operator(t, PreprocessingOpOrPunc::Ellipsis)) {
            /* [cpp.replace]/12: '# define' identifier lparen '...' ')';
               C++11's (N1653), [ext:clang_later_edition_features] in
               C++98 */
            if (behavior.has(LanguageFeature::VariadicMacros))
                diagnostics.issue(DiagnosticId::WarnCxx98CompatVariadicMacro,
                                  t.location);
            else
                diagnostics.issue(DiagnosticId::ExtVariadicMacro, t.location);
            t = directive_token();
            if (!is_operator(t, PreprocessingOpOrPunc::RightParenthesis)) {
                diagnostics.issue(DiagnosticId::ErrPpMissingRparenInMacroDef,
                                  t.location);
                return false;
            }
            /* [cpp.subst]/2: "An identifier __VA_ARGS__ that occurs in the
               replacement list shall be treated as if it were a parameter" */
            names.append(identifier("__VA_ARGS__", 11));
            m.variadic = true;
            return true;
        }
        if (is_end(t)) {
            diagnostics.issue(DiagnosticId::ErrPpMissingRparenInMacroDef,
                              t.location);
            return false;
        }
        if (!is_identifier(t)) {
            diagnostics.issue(DiagnosticId::ErrPpInvalidTokInArgList,
                              t.location);
            return false;
        }
        uint32_t id = identifier(t);
        for (uint32_t n : names)
            if (n == id) {
                quoted(
                    diagnostics.issue(DiagnosticId::ErrPpDuplicateNameInArgList,
                                      t.location),
                    t);
                return false;
            }
        names.append(id);
        t = directive_token();
        if (is_operator(t, PreprocessingOpOrPunc::RightParenthesis))
            return true;
        if (is_operator(t, PreprocessingOpOrPunc::Comma))
            continue;
        if (is_operator(t, PreprocessingOpOrPunc::Ellipsis) &&
            behavior.has(Extension::GnuNamedVariadicMacro)) {
            /* [ext:gnu_named_variadic_macro] the variable arguments
               named by the last parameter */
            diagnostics.issue(DiagnosticId::ExtNamedVariadicMacro, t.location);
            t = directive_token();
            if (!is_operator(t, PreprocessingOpOrPunc::RightParenthesis)) {
                diagnostics.issue(DiagnosticId::ErrPpMissingRparenInMacroDef,
                                  t.location);
                return false;
            }
            m.variadic = m.named_variadic = true;
            return true;
        }
        if (is_end(t))
            diagnostics.issue(DiagnosticId::ErrPpMissingRparenInMacroDef,
                              t.location);
        else
            diagnostics.issue(DiagnosticId::ErrPpExpectedCommaInArgList,
                              t.location);
        return false;
    }
}

/*
 * [cpp.scope]/2: "A preprocessing directive of the form # undef identifier
 * new-line causes the specified identifier no longer to be defined as a
 * macro name.  It is ignored if the specified identifier is not currently
 * defined as a macro name."
 */
void Preprocessor::directive_undef(const PreprocessingToken &directive)
{
    (void)directive;
    PreprocessingToken name = directive_token();
    if (!check_macro_name(name, false)) {
        skip_rest_of_directive();
        return;
    }
    uint32_t id = identifier(name);
    int32_t m = identifier_states[id].macro;
    if (m >= 0) {
        /* [impl.clang] not in "<built-in>" itself: a driver's predefines
           undefine what an option turns off (-fno-exceptions:
           __cpp_exceptions) */
        bool in_predefines = inclusions.back().file->index == predefines_file;
        if (is_language_defined(macros[static_cast<size_t>(m)]) &&
            !system_header_at(name.location) && !in_predefines)
            diagnostics.issue(DiagnosticId::ExtPpUndefBuiltinMacro,
                              name.location);
        warn_unused_macro(m);
        identifier_states[id].macro = -1;
        Optional<const SourceFiles::Entry &> defined =
            files.find(macros[static_cast<size_t>(m)].location);
        Optional<const SourceFiles::Entry &> undone = files.find(name.location);
        if (defined && undone && defined->index != undone->index)
            identifier_states[id].undefined_at = name.location;
    }
    expect_end_of_directive("undef");
}

/* ---- [cpp.replace]/12-15: invocations of function-like macros ---------- */

/*
 * [cpp.replace]/12: "Each subsequent instance of the function-like macro
 * name followed by a ( as the next preprocessing token introduces the
 * sequence of preprocessing tokens that is replaced by the replacement list
 * ...  The replaced sequence of preprocessing tokens is terminated by the
 * matching ) preprocessing token, skipping intervening matched pairs of left
 * and right parenthesis preprocessing tokens.  Within the sequence of
 * preprocessing tokens making up an invocation of a function-like macro,
 * new-line is considered a normal white-space character."
 *
 * [cpp.replace]/13: "The individual arguments within the list are separated
 * by comma preprocessing tokens, but comma preprocessing tokens between
 * matching inner parentheses do not separate arguments."  /15: the variable
 * arguments are one, commas included.
 */
bool Preprocessor::collect_arguments(const PreprocessingToken &name,
                                     const MacroDefinition &m,
                                     OwnedArray<Argument> &arguments,
                                     OwnedArray<PreprocessingToken> &tokens,
                                     PreprocessingToken *right_parenthesis)
{
    unsigned depth = 0;
    auto begin = tokens.size();
    variadic_elided = false;
    collecting_arguments++;
    for (;;) {
        PreprocessingToken t;
        bool more = read_unexpanded(t);
        if (!more || t.kind == PreprocessingTokenKind::EndOfFile) {
            collecting_arguments--;
            diagnostics.issue(DiagnosticId::ErrUntermMacroInvoc, name.location);
            if (more)
                unread_file_token(t);
            return false;
        }
        if (is_operator(t, PreprocessingOpOrPunc::LeftParenthesis))
            depth++;
        else if (is_operator(t, PreprocessingOpOrPunc::RightParenthesis)) {
            if (depth-- == 0) {
                arguments.append({.begin = begin,
                                  .end = tokens.size(),
                                  .expanded_begin = -1,
                                  .expanded_end = -1});
                *right_parenthesis = t;
                break;
            }
        } else if (is_operator(t, PreprocessingOpOrPunc::Comma) && depth == 0 &&
                   !(m.variadic && arguments.size() + 1 >= m.parameter_count)) {
            arguments.append({.begin = begin,
                              .end = tokens.size(),
                              .expanded_begin = -1,
                              .expanded_end = -1});
            begin = tokens.size();
            continue;
        }
        tokens.append(t);
    }
    collecting_arguments--;

    /* f() has one empty argument when f has one parameter, none when it has
       none */
    if (m.parameter_count == 0 && arguments.size() == 1 &&
        arguments[0].begin == arguments[0].end)
        arguments.clear();
    if (m.variadic && m.parameter_count == 1 && arguments.size() == 1 &&
        arguments[0].begin == arguments[0].end)
        variadic_elided = true;
    if (!behavior.has(LanguageFeature::VariadicMacros))
        for (const Argument &a : arguments)
            if (a.begin == a.end && m.parameter_count)
                diagnostics.issue(DiagnosticId::ExtEmptyFnmacroArg,
                                  right_parenthesis->location);

    /* [cpp.replace]/5: "the number of arguments (including those arguments
       consisting of no preprocessing tokens) in an invocation of a
       function-like macro shall equal the number of parameters in the macro
       definition.  Otherwise, there shall be at least as many arguments in
       the invocation as there are parameters in the macro definition
       (excluding the ...)." */
    size_t n = arguments.size();
    if (n > m.parameter_count) {
        const Argument &extra = arguments[m.parameter_count];
        SourceLocation at = right_parenthesis->location;
        if (extra.begin < extra.end)
            at = tokens[extra.begin].location;
        diagnostics.issue(DiagnosticId::ErrTooManyArgsInMacroInvoc, at);
        quoted(diagnostics.issue(DiagnosticId::NoteMacroHere, m.location),
               name);
        return false;
    }
    if (n < m.parameter_count) {
        if (m.variadic && n + 1 == m.parameter_count) {
            /* the variable arguments left out: C++20's [cpp.replace]/5;
               [ext:clang_later_edition_features] before C++20 */
            if (!behavior.has(LanguageFeature::VariadicArgumentsMayBeOmitted))
                diagnostics.issue(DiagnosticId::ExtCxxMissingVarargsArg,
                                  right_parenthesis->location);
            else
                diagnostics.issue(
                    DiagnosticId::WarnCxx17CompatMissingVarargsArg,
                    right_parenthesis->location);
            auto at = tokens.size();
            arguments.append({.begin = at,
                              .end = at,
                              .expanded_begin = -1,
                              .expanded_end = -1});
            variadic_elided = true;
        } else {
            diagnostics.issue(DiagnosticId::ErrTooFewArgsInMacroInvoc,
                              right_parenthesis->location);
            quoted(diagnostics.issue(DiagnosticId::NoteMacroHere, m.location),
                   name);
            return false;
        }
    }
    return true;
}

} // namespace cplusplus
