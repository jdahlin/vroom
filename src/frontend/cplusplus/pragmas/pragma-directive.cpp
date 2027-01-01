/*
 * pragma-directive.cpp: [cpp.pragma] Pragma directive.
 *
 * [cpp.pragma]/1: "A preprocessing directive of the form # pragma
 * pp-tokens_opt new-line causes the implementation to behave in an
 * implementation-defined manner. ... Any pragma that is not recognized by
 * the implementation is ignored."
 *
 * Every pragma is an implementation's.  Those of phase 4 that GCC and clang
 * have (once, push_macro, pop_macro, GCC poison, GCC system_header,
 * message, GCC warning, GCC error) are ext/gnu/pragmas.cpp; those of later
 * phases (pack, STDC, clang diagnostic, ...) are recognized and left here.
 * [impl.clang] Clang warns of the others with -Wunknown-pragmas.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

uint32_t Preprocessor::identifier(const PreprocessingToken &t)
{
    if (t.identifier)
        return t.identifier - 1;
    OwnedBuffer spelling;
    files.spelling(t, spelling.get());
    return files.identifiers.intern_written(spelling.data(), spelling.size());
}

/* the contents of a character string literal ([cpp.line]/4), its escape
   sequences replaced; false if the token is none */
bool Preprocessor::string_contents(const PreprocessingToken &t,
                                   OwnedBuffer &out)
{
    if (t.kind != PreprocessingTokenKind::StringLiteral ||
        t.prefix != EncodingPrefix::None)
        return false;
    LiteralValue string = files.value_of(files.convert(t));
    const uint32_t *units = files.phase7().string_code_units();
    out.clear();
    for (uint32_t i = 0; i < string.string_length; i++) {
        char c = static_cast<char>(units[string.string_offset + i]);
        common::buffer_append(out.get(), &c, 1);
    }
    return true;
}

bool spelled_as(const SourceFiles &files, const PreprocessingToken &t,
                const char *word)
{
    if (!is_identifier(t))
        return false;
    OwnedBuffer b;
    files.spelling(t, b.get());
    return b.size() == strlen(word) && !memcmp(b.data(), word, b.size());
}

/* whether the token is the punctuator text */
static bool punctuator_is(const SourceFiles &files, const PreprocessingToken &t,
                          const char *text)
{
    OwnedBuffer b;
    files.spelling(t, b.get());
    return b.size() == strlen(text) && !memcmp(b.data(), text, b.size());
}

/* the first words of the pragmas clang knows, of any phase */
static bool known_pragma(Preprocessor &p, const PreprocessingToken &t)
{
    static constexpr auto known =
        std::to_array<const char *>({"once",
                                     "push_macro",
                                     "pop_macro",
                                     "GCC",
                                     "clang",
                                     "STDC",
                                     "pack",
                                     "message",
                                     "comment",
                                     "weak",
                                     "redefine_extname",
                                     "omp",
                                     "unroll",
                                     "nounroll",
                                     "unroll_and_jam",
                                     "nounroll_and_jam",
                                     "align",
                                     "options",
                                     "ms_struct",
                                     "mark",
                                     "region",
                                     "endregion",
                                     "include_alias",
                                     "detect_mismatch",
                                     "execution_character_set",
                                     "warning",
                                     "optimize",
                                     "float_control",
                                     "fenv_access",
                                     "fp_contract",
                                     "managed",
                                     "init_seg",
                                     "section",
                                     "data_seg",
                                     "bss_seg",
                                     "const_seg",
                                     "code_seg",
                                     "intrinsic",
                                     "function",
                                     "alloc_text",
                                     "strict_gs_check",
                                     "loop",
                                     "vtordisp",
                                     "pointers_to_members",
                                     "export",
                                     "hdrstop",
                                     "visibility",
                                     "redefine_extname",
                                     "OPENCL",
                                     "acc",
                                     "FENV_ACCESS"});
    for (const char *k : known)
        if (spelled_as(p.files, t, k))
            return true;
    return false;
}

/* [lex.icon]: whether it is an integer-suffix, or none */
static bool integer_suffix(const char *p, const char *stop)
{
    bool is_unsigned = p < stop && (*p == 'u' || *p == 'U');
    if (is_unsigned)
        p++;
    if (p < stop && (*p == 'l' || *p == 'L')) {
        char first = *p++;
        if (p < stop && *p == first)
            p++;
    } else if (p < stop && (*p == 'z' || *p == 'Z')) {
        p++;
    }
    if (!is_unsigned && p < stop && (*p == 'u' || *p == 'U'))
        p++;
    return p == stop;
}

/* the packing a number token sets: an integer literal of any base and
   suffix (0 the default, the powers of two to 16), else invalid */
struct Packing {
    bool valid;
    uint8_t value;
};
static Packing packing(const SourceFiles &files, const PreprocessingToken &n)
{
    OwnedBuffer spelled;
    files.spelling(n, spelled.get());
    const char *p = spelled.data();
    const char *stop = p + spelled.size();
    unsigned base = 10;
    if (stop - p > 1 && p[0] == '0') {
        base = 8;
        if (stop - p > 2 && (p[1] == 'x' || p[1] == 'X')) {
            base = 16;
            p += 2;
        } else if (stop - p > 2 && (p[1] == 'b' || p[1] == 'B')) {
            base = 2;
            p += 2;
        }
    }
    /* [lex.icon]: digits with ' separators, then an optional suffix (u,
       l, ll in either case and order), whatever the spelling's length */
    unsigned long long value = 0;
    bool digits = false;
    for (; p < stop; p++) {
        if (*p == '\'')
            continue;
        unsigned digit = 99;
        if (*p >= '0' && *p <= '9')
            digit = static_cast<unsigned>(*p - '0');
        else if (*p >= 'a' && *p <= 'f')
            digit = static_cast<unsigned>(*p - 'a') + 10;
        else if (*p >= 'A' && *p <= 'F')
            digit = static_cast<unsigned>(*p - 'A') + 10;
        if (digit >= base)
            break;
        digits = true;
        value = value * base + digit;
        if (value > 16)
            return {.valid = false, .value = 0};
    }
    if (!digits || !integer_suffix(p, stop) || (value & (value - 1)) != 0)
        return {.valid = false, .value = 0};
    return {.valid = true, .value = static_cast<uint8_t>(value)};
}

/* a layout pragma's tokens in turn, for the pragma to act on as it reads */
class LayoutPragmaReader
{
  public:
    LayoutPragmaReader(SourceFiles &files, DiagnosticConsumer &diagnostics,
                       const PreprocessingToken *t, size_t count)
        : files(files), diagnostics(diagnostics), t(t), count(count)
    {
        files.spelling(t[0], name.get());
        common::buffer_append(name.get(), "", 1);
    }

    bool at_end() const
    {
        return at == count;
    }
    bool at_word() const
    {
        return !at_end() && is_identifier(t[at]);
    }
    /* an identifier once a token: no keyword */
    bool at_label() const
    {
        if (!at_word())
            return false;
        OwnedBuffer b;
        files.spelling(t[at], b.get());
        return lookup_keyword(files.behavior, b.data(), b.size()) < 0;
    }
    bool at_number() const
    {
        return !at_end() && t[at].kind == PreprocessingTokenKind::PpNumber;
    }
    bool at_closing() const
    {
        return !at_end() && punctuator_is(files, t[at], ")");
    }
    const PreprocessingToken &take()
    {
        return t[at++];
    }
    bool word(const char *text)
    {
        bool found = !at_end() && spelled_as(files, t[at], text);
        if (found)
            at++;
        return found;
    }
    bool punctuator(const char *text)
    {
        bool found = !at_end() && punctuator_is(files, t[at], text);
        if (found)
            at++;
        return found;
    }
    /* a warning with the pragma's name, where the reader is */
    void warn(DiagnosticId id)
    {
        SourceLocation where = t[count - 1].location + t[count - 1].extent;
        if (!at_end())
            where = t[at].location;
        diagnostics.issue(id, where) << name.data();
    }

  private:
    SourceFiles &files;
    DiagnosticConsumer &diagnostics;
    const PreprocessingToken *t;
    size_t count;
    size_t at = 1;
    OwnedBuffer name;
};

/* Microsoft's "vtordisp([push[,]] [N])", N 0, 1, 2, off or on, "vtordisp(pop)"
   and "vtordisp()", which goes back to none.  As cl.exe reads it: each word acts
   where it stands, whatever follows it; clang ignores a malformed one whole */
static void displacement_pragma(SourceFiles &files,
                                DiagnosticConsumer &diagnostics,
                                LayoutPragmaReader read,
                                const PreprocessingToken &name)
{
    uint8_t &current = files.layout_pragma.displacement;
    if (!read.punctuator("(")) {
        read.warn(DiagnosticId::PragmaExpectedLparen);
        return;
    }
    bool pushed = false;
    if (read.word("push")) {
        files.displacement_stack.append(current);
        pushed = true;
    }
    if (!pushed && read.word("pop")) {
        if (files.displacement_stack.empty()) {
            diagnostics.issue(DiagnosticId::PragmaPopFailed, name.location)
                << "vtordisp" << "stack empty";
        } else {
            current = files.displacement_stack.back();
            files.displacement_stack.resize(files.displacement_stack.size() -
                                            1);
        }
    } else if (!pushed && read.at_closing()) {
        current = LayoutPragmas().displacement;
    } else if (!pushed || read.punctuator(",")) {
        if (read.word("off")) {
            current = 0;
        } else if (read.word("on")) {
            current = 1;
        } else if (read.at_number()) {
            const PreprocessingToken &written = read.take();
            Packing number = packing(files, written);
            if (!number.valid || number.value > 2) {
                diagnostics.issue(DiagnosticId::PragmaExpectedInteger,
                                  written.location)
                    << 0 << 2 << "vtordisp";
                return;
            }
            current = number.value;
        } else {
            read.warn(DiagnosticId::PragmaInvalidAction);
            return;
        }
    }
    if (!read.punctuator(")"))
        read.warn(DiagnosticId::PragmaExpectedPunctuator);
    else if (!read.at_end())
        read.warn(DiagnosticId::PragmaExtraTokens);
}

/* a label's identity: its spelling's place among the labels seen (1 + the
   offset; never 0) */
static uint32_t pack_label(SourceFiles &files, const PreprocessingToken &n)
{
    OwnedBuffer b;
    files.spelling(n, b.get());
    const char *names = files.pack_label_names.data();
    size_t end = files.pack_label_names.size();
    for (size_t at = 0; at < end; at += strlen(names + at) + 1)
        if (strlen(names + at) == b.size() &&
            !memcmp(names + at, b.data(), b.size()))
            return static_cast<uint32_t>(at + 1);
    common::buffer_append(files.pack_label_names.get(), b.data(), b.size());
    common::buffer_append(files.pack_label_names.get(), "", 1);
    return static_cast<uint32_t>(end + 1);
}

/* #pragma pack ([ext.clang], GCC and MSVC's): "pack(N)" sets the packing,
   "pack()" resets it, "pack(push[, id][, N])" and "pack(pop[, id][, N])" keep
   a stack of it.  A malformed one is ignored; cl.exe and GCC apply one with
   tokens after it */
static void pack_pragma(SourceFiles &files, DiagnosticConsumer &diagnostics,
                        LayoutPragmaReader read, const PreprocessingToken &name)
{
    if (!read.punctuator("(")) {
        read.warn(DiagnosticId::PragmaExpectedLparen);
        return;
    }
    bool push = read.word("push");
    bool pop = !push && read.word("pop");
    bool operands = !push && !pop;
    if (operands && read.word("show"))
        operands = false;
    else if (operands && read.at_word()) {
        read.warn(DiagnosticId::PragmaInvalidAction);
        return;
    }
    bool reset = operands && read.at_closing();
    if ((push || pop) && read.punctuator(","))
        operands = true;
    uint32_t label = 0;
    if ((push || pop) && operands && read.at_label()) {
        label = pack_label(files, read.take());
        operands = read.punctuator(",");
    }
    Packing number = {.valid = false, .value = 0};
    bool numbered = operands && read.at_number();
    if (numbered)
        number = packing(files, read.take());
    else if (operands && (push || pop)) {
        read.warn(DiagnosticId::PragmaPackMalformed);
        return;
    }
    if (!read.punctuator(")")) {
        read.warn(DiagnosticId::PragmaExpectedRparen);
        return;
    }
    if (!read.at_end()) {
        read.warn(DiagnosticId::PragmaExtraTokens);
        if (!files.behavior.microsoft_abi)
            return;
    }
    /* (0 is the default to clang, no packing to cl.exe, which pushes the
       default for one and pops all the same) */
    if (files.behavior.microsoft_abi && !number.value)
        number.valid = false;
    if (numbered && !number.valid) {
        diagnostics.issue(DiagnosticId::PragmaPackInvalidAlignment,
                          name.location);
        if (!files.behavior.microsoft_abi)
            return;
        number.value = 0;
        numbered = push;
    }
    if (push) {
        files.pack_stack.append(files.pack_pragma);
        files.pack_labels.append(label);
    }
    if (pop) {
        /* the entries down to the one that label names (none by that name:
           nothing is popped) */
        size_t keep = files.pack_stack.size();
        if (!keep)
            diagnostics.issue(DiagnosticId::PragmaPopFailed, name.location)
                << "pack" << "stack empty";
        while (keep && label && files.pack_labels[keep - 1] != label)
            keep--;
        if (keep) {
            files.pack_pragma = files.pack_stack[keep - 1];
            files.pack_stack.resize(keep - 1);
            files.pack_labels.resize(keep - 1);
        }
    }
    if (numbered || reset)
        files.pack_pragma = number.value;
}

/* [impl.clang] "options align=NAME" and "align=NAME": an entry on pack's
   stack, which reset takes off.  A malformed one is ignored */
static void align_pragma(SourceFiles &files, DiagnosticConsumer &diagnostics,
                         LayoutPragmaReader read,
                         const PreprocessingToken &name)
{
    if (spelled_as(files, name, "options") && !read.word("align"))
        return;
    if (!read.punctuator("="))
        return;
    bool reset = read.word("reset");
    bool packed = !reset && read.word("packed");
    bool natural =
        !reset && !packed &&
        (read.word("natural") || read.word("native") || read.word("power"));
    /* (analysis has no rules for mac68k, which clang has for macOS alone) */
    if (reset || read.word("mac68k"))
        files.layout_pragma.unknown = !reset;
    if (!read.at_end())
        return;
    if (packed || natural) {
        files.pack_stack.append(files.pack_pragma);
        files.pack_labels.append(0);
        files.pack_pragma = static_cast<uint8_t>(packed);
    } else if (reset && files.pack_stack.empty()) {
        diagnostics.issue(DiagnosticId::PragmaPopFailed, name.location)
            << "options align=reset" << "stack empty";
    } else if (reset) {
        files.pack_pragma = files.pack_stack.back();
        files.pack_stack.resize(files.pack_stack.size() - 1);
        files.pack_labels.resize(files.pack_labels.size() - 1);
    }
}

/*
 * The state of the pragmas that change the layout of classes: pack,
 * "ms_struct on|off|reset", "options align=NAME" and "align", vtordisp and
 * init_seg.
 */
void Preprocessor::layout_pragma_directive(const PreprocessingToken *t,
                                           size_t count)
{
    if (spelled_as(files, t[0], "pack")) {
        pack_pragma(files, diagnostics, {files, diagnostics, t, count}, t[0]);
    } else if (spelled_as(files, t[0], "ms_struct")) {
        files.layout_pragma.ms_struct =
            count > 1 && spelled_as(files, t[1], "on");
    } else if (spelled_as(files, t[0], "options") ||
               spelled_as(files, t[0], "align")) {
        align_pragma(files, diagnostics, {files, diagnostics, t, count}, t[0]);
    } else if (spelled_as(files, t[0], "vtordisp") &&
               files.behavior.microsoft_abi) {
        displacement_pragma(files, diagnostics, {files, diagnostics, t, count},
                            t[0]);
    } else if (spelled_as(files, t[0], "init_seg") &&
               files.behavior.microsoft_abi) {
        files.layout_pragma.initializer_segment = true;
    }
    files.layout_pragma.alignment_limit = files.pack_pragma;
}

/*
 * [ext:clang_pragma_attribute] "clang attribute push (attribute,
 * apply_to = ...)" and "clang attribute pop" (clang Language Extensions,
 * #pragma clang attribute).  Only the target("...") attribute has an effect
 * here: it applies to every function defined until the pop.
 */
void Preprocessor::attribute_pragma_directive(const PreprocessingToken *t,
                                              size_t count)
{
    size_t verb = 2;
    /* an optional namespace: "NAME." before push and pop */
    if (count > 4 && punctuator_is(files, t[3], "."))
        verb = 4;
    if (verb >= count)
        return;
    if (spelled_as(files, t[verb], "pop")) {
        if (!files.target_stack.empty()) {
            files.target_pragma = files.target_stack.back();
            files.target_stack.resize(files.target_stack.size() - 1);
        }
        return;
    }
    if (!spelled_as(files, t[verb], "push"))
        return;
    files.target_stack.append(files.target_pragma);
    for (size_t i = verb + 1; i + 2 < count; i++) {
        if (!spelled_as(files, t[i], "target") &&
            !spelled_as(files, t[i], "__target__"))
            continue;
        if (!punctuator_is(files, t[i + 1], "(") ||
            !is_string_literal(t[i + 2]))
            continue;
        OwnedBuffer features;
        /* the enclosing push's first, then these */
        if (files.target_pragma) {
            const char *outer =
                files.target_strings.data() + files.target_pragma - 1;
            OwnedBuffer copy;
            common::buffer_append(copy.get(), outer, strlen(outer));
            common::buffer_append(features.get(), copy.data(), copy.size());
            common::buffer_append(features.get(), ",", 1);
        }
        for (size_t k = i + 2; k < count && is_string_literal(t[k]); k++) {
            OwnedBuffer spelling;
            files.spelling(t[k], spelling.get());
            if (spelling.size() >= 2)
                common::buffer_append(features.get(), spelling.data() + 1,
                                      spelling.size() - 2);
        }
        common::buffer_append(features.get(), "", 1);
        files.target_pragma =
            static_cast<uint32_t>(files.target_strings.size() + 1);
        common::buffer_append(files.target_strings.get(), features.data(),
                              features.size());
    }
}

/* [cpp.pragma] "STDC FP_CONTRACT ON|OFF|DEFAULT"; [impl.clang] "clang fp
   contract(on|off|fast)" and Microsoft's "fp_contract(on|off)" */
void Preprocessor::contraction_pragma_directive(const PreprocessingToken *t,
                                                size_t count)
{
    using Contraction = SourceFiles::Contraction;
    Optional<PreprocessingToken> value;
    if (count > 2 && (spelled_as(files, t[0], "fp_contract") ||
                      (spelled_as(files, t[0], "STDC") &&
                       spelled_as(files, t[1], "FP_CONTRACT"))))
        value = t[2];
    else if (count > 4 && spelled_as(files, t[0], "clang") &&
             spelled_as(files, t[1], "fp"))
        for (size_t i = 2; i + 2 < count; i++)
            if (spelled_as(files, t[i], "contract"))
                value = t[i + 2];
    if (!value)
        return;
    if (spelled_as(files, *value, "OFF") || spelled_as(files, *value, "off"))
        files.contraction_pragma = Contraction::Off;
    else if (spelled_as(files, *value, "ON") ||
             spelled_as(files, *value, "on") ||
             spelled_as(files, *value, "fast"))
        files.contraction_pragma = Contraction::On;
    else if (spelled_as(files, *value, "DEFAULT"))
        files.contraction_pragma = Contraction::Default;
    else
        return;
    files.contraction_pragmas++;
}

/* [impl.clang]: "float_control(push)" saves the state and
   "float_control(pop)" restores it; "float_control(precise, on, push)" saves
   it before the change; any other changes the environment */
void Preprocessor::floating_point_pragma_directive(const PreprocessingToken *t,
                                                   size_t count)
{
    using Mode = SourceFiles::FloatingRoundingMode;
    OwnedArray<Mode> &stack = files.floating_point_pragma_stack;
    if (count >= 4 && spelled_as(files, t[0], "float_control")) {
        if (count == 4 && spelled_as(files, t[2], "pop") && !stack.empty()) {
            files.floating_point_pragma = stack.back();
            stack.resize(stack.size() - 1);
            return;
        }
        if (spelled_as(files, t[count - 2], "push")) {
            stack.append(files.floating_point_pragma);
            if (count == 4)
                return;
        }
    }
    if (count >= 4 && spelled_as(files, t[0], "float_control") &&
        spelled_as(files, t[2], "except")) {
        /* (values are the same; what is raised when is not) */
        if (count > 4 && spelled_as(files, t[4], "on"))
            files.floating_point_pragma_seen = true;
        return;
    }
    if (count > 2 && spelled_as(files, t[0], "STDC") &&
        spelled_as(files, t[1], "FENV_ROUND")) {
        if (spelled_as(files, t[2], "FE_TONEAREST"))
            files.floating_point_pragma = Mode::Tonearest;
        else if (spelled_as(files, t[2], "FE_DOWNWARD"))
            files.floating_point_pragma = Mode::Downward;
        else if (spelled_as(files, t[2], "FE_UPWARD"))
            files.floating_point_pragma = Mode::Upward;
        else if (spelled_as(files, t[2], "FE_TOWARDZERO"))
            files.floating_point_pragma = Mode::Towardzero;
        else
            files.floating_point_pragma = Mode::Unknown;
        files.floating_point_pragma_seen = true;
        return;
    }
    files.floating_point_pragma = Mode::Unknown;
    files.floating_point_pragma_seen = true;
}

/*
 * [ext:gnu_pragmas] "GCC visibility push(default | hidden | internal |
 * protected)" and "GCC visibility pop" (GCC manual, Visibility Pragmas):
 * the visibility of what is declared until the matching pop.
 */
void Preprocessor::visibility_pragma_directive(const PreprocessingToken *t,
                                               size_t count)
{
    SourceLocation end = t[count - 1].location + t[count - 1].extent;
    if (count > 2 && spelled_as(files, t[2], "pop")) {
        if (count > 3) {
            diagnostics.issue(DiagnosticId::PragmaExtraTokens, t[3].location)
                << "visibility";
            return;
        }
        if (files.visibility_stack.empty()) {
            diagnostics.issue(DiagnosticId::PragmaPopVisibilityMismatch,
                              t[2].location);
            return;
        }
        files.visibility_pragma = files.visibility_stack.back();
        files.visibility_stack.resize(files.visibility_stack.size() - 1);
        return;
    }
    if (count <= 2 || !spelled_as(files, t[2], "push")) {
        SourceLocation at = end;
        if (count > 2)
            at = t[2].location;
        diagnostics.issue(DiagnosticId::PragmaExpectedIdentifier, at)
            << "visibility";
        return;
    }
    if (count <= 3 || !punctuator_is(files, t[3], "(")) {
        SourceLocation at = end;
        if (count > 3)
            at = t[3].location;
        diagnostics.issue(DiagnosticId::PragmaExpectedLparen, at)
            << "visibility";
        return;
    }
    if (count <= 4 || !is_identifier(t[4])) {
        SourceLocation at = end;
        if (count > 4)
            at = t[4].location;
        diagnostics.issue(DiagnosticId::PragmaExpectedIdentifier, at)
            << "visibility";
        return;
    }
    if (count <= 5 || !punctuator_is(files, t[5], ")")) {
        SourceLocation at = end;
        if (count > 5)
            at = t[5].location;
        diagnostics.issue(DiagnosticId::PragmaExpectedRparen, at)
            << "visibility";
        return;
    }
    if (count > 6) {
        diagnostics.issue(DiagnosticId::PragmaExtraTokens, t[6].location)
            << "visibility";
        return;
    }
    auto value = PragmaVisibility::None;
    if (spelled_as(files, t[4], "default")) {
        value = PragmaVisibility::Default;
    } else if (spelled_as(files, t[4], "hidden") ||
               spelled_as(files, t[4], "internal")) {
        value = PragmaVisibility::Hidden;
    } else if (spelled_as(files, t[4], "protected")) {
        value = PragmaVisibility::Protected;
    } else {
        OwnedBuffer spelling;
        files.spelling(t[4], spelling.get());
        diagnostics
            .issue(DiagnosticId::AttributeUnknownVisibility, t[1].location)
            .text(spelling.data(), spelling.size());
        return;
    }
    files.visibility_stack.append(files.visibility_pragma);
    files.visibility_pragma = {.value = value,
                               .push = ++files.visibility_pushes};
}

/*
 * [ext:gnu_pragmas] "weak symbol", "weak symbol1 = symbol2" (GCC manual,
 * Weak Pragmas) and "redefine_extname oldname newname" (Symbol-Renaming
 * Pragmas): kept for the analysis, which knows the declarations.
 */
void Preprocessor::symbol_pragma_directive(const PreprocessingToken *t,
                                           size_t count)
{
    SymbolPragma asked;
    asked.weak = spelled_as(files, t[0], "weak");
    const char *kind = "redefine_extname";
    if (asked.weak)
        kind = "weak";
    size_t other = 2;
    size_t end = 3;
    if (asked.weak && count > 2 && punctuator_is(files, t[2], "=")) {
        other = 3;
        end = 4;
    } else if (asked.weak) {
        other = 0;
        end = 2;
    }
    for (size_t i : {size_t{1}, other}) {
        if (!i || (i < count && is_identifier(t[i])))
            continue;
        SourceLocation at = t[count - 1].location + t[count - 1].extent;
        if (i < count)
            at = t[i].location;
        diagnostics.issue(DiagnosticId::PragmaExpectedIdentifier, at) << kind;
        return;
    }
    if (count > end) {
        diagnostics.issue(DiagnosticId::PragmaExtraTokens, t[end].location)
            << kind;
        return;
    }
    asked.name = identifier(t[1]) + 1;
    if (other)
        asked.other = identifier(t[other]) + 1;
    asked.at = t[1].location;
    files.symbol_pragmas.append(asked);
}

/* the pp-tokens of a pragma directive or of a _Pragma ([cpp.pragma.op]) */
void Preprocessor::execute_pragma(const PreprocessingToken *t, size_t count,
                                  SourceLocation at)
{
    (void)at;
    if (!count)
        return;
    /* [ext:gnu_pragmas], gnu_push_pop_macro, gnu_pragma_message */
    if (gnu_pragma(t, count))
        return;
    /* what changes the floating-point environment a constant is evaluated
       in; reassociate and reciprocal (#pragma clang fp) change none of it, and
       contraction has a state of its own */
    bool environment = spelled_as(files, t[0], "float_control") ||
                       spelled_as(files, t[0], "fenv_access") ||
                       (count > 1 && spelled_as(files, t[0], "STDC") &&
                        (spelled_as(files, t[1], "FENV_ACCESS") ||
                         spelled_as(files, t[1], "FENV_ROUND")));
    /* (`clang fp` has several clauses, in any order) */
    if (count > 2 && spelled_as(files, t[0], "clang") &&
        spelled_as(files, t[1], "fp"))
        for (size_t i = 2; i < count; i++)
            environment = environment ||
                          spelled_as(files, t[i], "exceptions") ||
                          spelled_as(files, t[i], "eval_method");
    if (environment)
        floating_point_pragma_directive(t, count);
    contraction_pragma_directive(t, count);
    layout_pragma_directive(t, count);
    if (count > 1 && spelled_as(files, t[0], "clang") &&
        spelled_as(files, t[1], "attribute") &&
        files.behavior.has(Extension::ClangPragmaAttribute))
        attribute_pragma_directive(t, count);
    if (count > 1 && spelled_as(files, t[0], "GCC") &&
        spelled_as(files, t[1], "visibility"))
        visibility_pragma_directive(t, count);
    if (spelled_as(files, t[0], "weak") ||
        spelled_as(files, t[0], "redefine_extname"))
        symbol_pragma_directive(t, count);
    if (!known_pragma(*this, t[0]))
        diagnostics.issue(DiagnosticId::WarnPragmaIgnored, t[0].location);
}

void Preprocessor::pragma_text(const char *text, size_t length,
                               SourceLocation origin, bool exact)
{
    SourceFiles::Entry &e =
        files.add_text("<scratch space>", text, length, true);
    e.c_origin = origin;
    e.c_origin_exact = exact;
    OwnedArray<PreprocessingToken> tokens;

    for (PreprocessingToken p = files.next(e);
         p.kind != PreprocessingTokenKind::EndOfFile; p = files.next(e))
        tokens.append(p);
    if (tokens.empty())
        return;
    pragma_end = tokens.back().location + tokens.back().extent;
    execute_pragma(tokens.data(), tokens.size(), tokens[0].location);
}

} // namespace cplusplus

} // extern "C++"
