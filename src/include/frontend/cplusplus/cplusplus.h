/*
 * cplusplus.h: the C++ front end written against the standard.
 *
 * Every type, function and variable here is named after the term the
 * standard uses for it (work/spec/cxx-spec, n4861), and the code is organised as
 * the standard is: one directory per clause, one file per subclause
 * (src/frontend/cplusplus/lexer/integer-literal.cpp is [lex.icon]).  A comment
 * that cites "[label]/N" refers to paragraph N of work/spec/cxx-spec/.../label.md;
 * "[label]/N.M" is item M of the list in that paragraph.  Grammar quoted in a
 * comment is the spec's, with "_opt" for its subscript opt.
 * (A checker of every citation and quoted production is planned:
 * doc/PLAN-cxx-spec.md.)
 *
 * Where clang (the reference implementation) chooses differently from n4861,
 * because of a later paper adopted as a defect report or an extension, the
 * comment says so and names the paper.
 *
 * C++20 without exceptions, RTTI or the standard library.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_H
#define VCC_FRONTEND_CPLUSPLUS_H

#include "arch/x64/x86features.h"
#include "common/int128.h"
#include "diag/warning-choice.h"
#include "frontend/vector-conversions.h"
#include <stddef.h>
#include <stdint.h>
#include <array>

#include "frontend/cplusplus/c-headers.h"
#include "frontend/cplusplus/enum-array.h"
#include "frontend/cplusplus/diagnostic-messages.h"
#include "frontend/cplusplus/extensions.h"
#include "frontend/cplusplus/fundamental-types.h"
#include "frontend/cplusplus/language-features.h"
#include "frontend/cplusplus/operator-or-punctuator.h"
#include "frontend/cplusplus/owned.h"
#include "frontend/cplusplus/optional.h"
#include "frontend/cplusplus/identifier-table.h"

namespace port
{
struct FileStat;
} // namespace port

namespace pp
{
struct Context;
struct CxxFileToken;
struct CxxToken;
struct Ptok;
} // namespace pp

namespace cplusplus
{

class SourceFiles;

/* the front end's byte views, so that the other files need no
   reinterpret_cast of their own */

inline const char *chars_of(const unsigned char *bytes)
{
    /* reinterpret_cast: char may alias any object, and both are one byte */
    return reinterpret_cast<const char *>(bytes);
}

inline const unsigned char *bytes_of(const char *characters)
{
    /* reinterpret_cast: unsigned char may alias any object */
    return reinterpret_cast<const unsigned char *>(characters);
}

/* an array's object representation, to hash it: T has no padding */
template <class T> inline const char *object_bytes(const T *p)
{
    static_assert(__has_unique_object_representations(T));
    /* reinterpret_cast: char may alias any object */
    return reinterpret_cast<const char *>(p);
}

/* ---- [intro.scope], [intro.defs], [intro.compliance] ------------------- */

/* [intro.scope]/1: the editions, StandardEdition, and [diff]: the changes
   between editions the front end asks about, LanguageFeature, each with its
   editions and where the standard records it: language-features.h */

/* [intro.compliance]/8: the extensions, Extension, by the implementation
   they come from, ExtensionVendor: extensions.h */

/*
 * [intro.defs] "implementation-defined behavior: behavior, for a well-formed
 * program construct and correct data, that depends on the implementation and
 * that each implementation documents".  This structure is that documentation:
 * every choice the front end makes that the standard leaves to the
 * implementation, plus the extensions ([intro.compliance]/8) that are on.
 */
struct ImplementationDefinedBehavior {
    /* -fcxx-analysis-notes: what the analysis did after syntax errors, to
       stderr (the sema suite reads it) */
    bool analysis_notes = false;
    /* -fcxx-analysis-statistics: the analysis's sizes and records made, to
       stderr */
    bool analysis_statistics = false;
    /* -fcheck-uninstantiated-templates: a function template's body is
       analysed where it is defined.  Off: on its first instantiation, and
       never without one ([temp.res]/8: "no diagnostic required") */
    bool check_uninstantiated_templates = false;
    /* [ext:gnu_check_new] -fcheck-new: a new-expression tests what every
       allocation function returns, also one that says it throws */
    bool new_checked = false;
    /* [class.access]: -fno-access-control, every member is accessible */
    bool access_checked = true;
    /* [class.copy.elision]/1: -fno-elide-constructors, a returned variable is
       copied or moved to the result */
    bool copies_elided = true;
    /* [stmt.dcl]/3: -fno-threadsafe-statics, no other thread initializes a
       block's static variable */
    bool statics_thread_safe = true;
    /* [basic.start.term]: -fno-use-cxa-atexit, destructors are registered with
       atexit */
    bool exit_destructors_by_library = true;
    /* [dcl.enum]/7: -fshort-enums, the underlying type is the smallest that
       has the values */
    bool short_enumerations = false;
    /* -fpack-struct=N: what #pragma pack has where there is none; 0: none */
    uint8_t packing = 0;
    /* [temp.inst]/16, [implimits]: -ftemplate-depth=N, how deep
       instantiations nest (clang's 1024) */
    uint32_t template_depth = 1024;
    /* [implimits]: -fconstexpr-depth=N, -fconstexpr-steps=N, how deep the
       calls of a constant evaluation nest and how many statements,
       iterations and calls it may take (0: any number) */
    uint32_t constexpr_depth = 512;
    uint32_t constexpr_steps = 1048576;
    /* [ext:gnu_library_builtins]: memcpy by its plain name is the builtin
       (no -fno-builtin or -fno-builtin-memcpy) */
    bool builtin_memcpy = true;
    /* ... and alloca, in a GNU mode alone */
    bool builtin_alloca = true;
    StandardEdition edition = StandardEdition::Cplusplus17;
    /* [intro.compliance]/8 extensions: GNU (-std=gnu++NN), Microsoft */
    bool gnu_extensions = true;
    bool microsoft_extensions = false;
    bool microsoft_compatibility = false;
    /* Select the Microsoft C++ object model, independently of target CPU. */
    bool microsoft_abi = false;
    /* [ext:microsoft_seh] a target that has structured exception handling
       (clang's: Windows) */
    bool seh_try = false;
    /* [ext:clang_blocks] -fblocks, on by default on Darwin as in clang */
    bool blocks = false;
    /* [ext:clang_objective_c] the language is Objective-C++ */
    bool objective_c = false;
    /* [impl.clang] a -Wthread-safety option: the attributes it reads are
       parsed, not passed over */
    bool thread_safety = false;
    /* [ext:clang_matrix_type] -fenable-matrix */
    bool enable_matrix = false;
    /* [ext:microsoft_declspec] -fdeclspec: __declspec a keyword without
       -fms-extensions (clang's DeclSpecKeyword) */
    bool declspec_keyword = false;
    /* not -fno-exceptions or -fno-cxx-exceptions */
    bool exceptions = true;
    /* not -fno-rtti */
    bool rtti = true;
    /* -pedantic-errors: an extension clang only warns about otherwise is
       an error (analysis refuses the construct, an rvalue reference
       before C++11) */
    bool pedantic_errors = false;
    /* -fsanitize-address-field-padding=N, N > 0: AddressSanitizer may put
       poisoned padding between a class's members (clang's
       mayInsertExtraPadding), which analysis does not lay out */
    bool address_field_padding = false;
    /* -faligned-allocation, -faligned-new and their -fno- forms: whether a type's alignment chooses the
       allocation and deallocation functions ([expr.new]/14); the edition's
       rule when neither is given */
    Optional<bool> aligned_new;
    /* -fsized-deallocation, -fno-sized-deallocation: whether a
       delete-expression passes the size ([expr.delete]/10); the edition's
       rule when neither is given */
    Optional<bool> sized_deallocation;
    /* [impl.clang] -flax-vector-conversions=: Context::vector_bits_convert */
    frontend::VectorConversions vector_conversions =
        frontend::VectorConversions::All;
    /* [lex.phases]/1.1: trigraphs are part of the phase 1 mapping before C++17 */
    bool trigraphs = false;
    /* [lex.digraph]/2: and, or, ... are alternative tokens (clang's
       -fno-operator-names turns that off) */
    bool operator_names = true;
    /* [lex.name]/1: '$' is an extended character allowed in identifiers */
    bool dollar_in_identifier = true;
    /* [basic.fundamental]/9: char8_t is a keyword from C++20, or by -fchar8_t */
    bool char8_t_keyword = false;
    /* [basic.fundamental]/7: whether plain char is signed */
    bool plain_char_is_signed = false;
    /* [basic.fundamental]/1: the widths in bits of the standard integer types */
    uint8_t int_width = 32, long_width = 64, long_long_width = 64;
    /* The pointer width is independent of long (Windows x64 is LLP64). */
    uint8_t pointer_width = 64;
    /* the target, of pp.h's enumeration (0: arm64 Linux) */
    int target = 0;
    bool x86_64 = false;
    bool wasm = false;
    /* its features by the command line (-maes, -march), none elsewhere */
    Optional<const X86Features &> x86_features = {};
    /* [basic.fundamental]/12: "The value representation of floating-point
       types is implementation-defined": IEEE binary32, binary64 and, for
       long double, binary128 (aarch64 Linux; 52 where it is binary64) */
    uint8_t long_double_fraction_bits = 112;
    /* ... its alignment in bytes when it is not its size (Emscripten: 8) */
    uint8_t long_double_alignment = 0;
    /* the widest _BitInt(N) (C23's BITINT_MAXWIDTH), clang's extension;
       [impl.clang] 128, x86-64 Linux 8388608 */
    uint32_t bit_precise_maximum_width = 128;
    /* [basic.fundamental]/8: wchar_t's width and signedness */
    uint8_t wchar_t_width = 32;
    bool wchar_t_is_signed = false;
    /* [ext:gnu_vector_size] a vector is aligned to its whole size (x86-64,
       WebAssembly); else to at most 16 bytes (arm64) */
    bool vector_alignment_uncapped = false;
    /* [impl.clang] __builtin_va_list is x86-64 System V's
       __va_list_tag[1], not AAPCS64's struct (a va_list passed as an
       argument or received as a parameter is a pointer to the tag) */
    bool va_list_is_array = false;
    /* Windows x64 va_list is a pointer, not the System V array or AAPCS struct. */
    bool va_list_is_pointer = false;
    /* [impl.clang] whether __has_attribute and __has_cpp_attribute claim
       clang::musttail: on x86-64 Linux, where Skia's and skcms's stages were
       checked to compile to jumps */
    bool claims_musttail = false;
    /* [ext:gnu_attributes] whether the target has preserve_most and
       preserve_all (not Windows x64 or WebAssembly) */
    bool claims_preserve_most = true;
    /* [temp.explicit]/12 [impl.clang]: an explicit instantiation
       declaration does not stop an inline function's implicit
       instantiation; clang emits one only when optimizing (to inline it):
       vcc then emits it where used, a plugin linking to a program that never
       exported it (LLVM's Bye.so and SmallVectorBase<unsigned>::size()) */
    bool inline_under_explicit_declaration = false;

    /* [impl.clang] Apple's arm64 lays classes out as the Itanium ABI says,
       but the "POD for the purpose of layout" is C++11's, and a packed
       class packs a field of every class */
    bool apple_layout = false;

    /* the choices of clang -cc1 -triple aarch64-unknown-linux-gnu -std=... */
    static ImplementationDefinedBehavior for_edition(StandardEdition edition,
                                                     bool gnu_extensions);
    /* whether the edition in effect has a feature ([diff]) */
    bool has(LanguageFeature feature) const;
    /* the vendors whose extensions are on (clang and GNU's always, as in
       clang; Microsoft's with -fms-extensions) */
    uint8_t extension_vendors = 1 << static_cast<int>(ExtensionVendor::Gnu) |
                                1 << static_cast<int>(ExtensionVendor::Clang);
    /* whether an extension is on */
    bool has(Extension e) const;
};

/* ---- source files: [lex.separate], [lex.phases], [cpp.line] ------------ */

/* [lex.separate]/1: "The text of the program is kept in units called source
   files".  A source location is the offset of a physical source file
   character in its source file (one source file per translation for now). */
using SourceLocation = uint32_t;

struct SourcePosition {
    const char *file_name;
    uint32_t line, column;
};

class SourceFile
{
  public:
    /* the characters of a file with none: its padding (source-files.cpp's
       source_file_padding) */
    static constexpr std::array<unsigned char, 64> no_characters = {};
    const char *name = "";
    /* [lex.phases]/1.1: the physical source file characters, followed by 16
       zero bytes so that a reader may look ahead without checking the end
       (none yet: the padding alone) */
    const unsigned char *physical_characters = no_characters.data();
    uint32_t size = 0;

    bool open(const char *path);
    void from_memory(const char *name, const char *text, size_t length);
    /* a file of text appended piece by piece (scratch space): capacity
       characters, all zero until written */
    void reserve(const char *name, uint32_t capacity);
    /* the piece's offset: text after a new-line that ends the previous
       piece; the file's size ends at the piece */
    uint32_t append(const char *text, size_t length);
    /* the position a diagnostic reports: physical line and column, or the
       presumed line and file name a line directive gave ([cpp.line]/3-4);
       the file name lives until the next add_line_directive */
    SourcePosition position(SourceLocation location) const;
    /* the line directives, in file order: from physical line `physical_line`
       (from 0, at `offset`) the lines are numbered from `line` */
    struct LineDirective {
        uint32_t offset, physical_line, line;
        const char *name;
    };
    size_t line_directive_count() const
    {
        return presumed_lines.size();
    }
    LineDirective line_directive(size_t i) const
    {
        const auto &d = presumed_lines[i];
        return {.offset = physical_line_starts[d.physical_line],
                .physical_line = d.physical_line,
                .line = d.presumed_line,
                .name = presumed_names.data() + d.name_offset};
    }
    void add_line_directive(SourceLocation next_line, uint32_t line,
                            const char *presumed_name, size_t length);

  private:
    OwnedArray<char> characters;
    /* or a mapping of the file and zero pages after it (open), unmapped
       with the file */
    struct Mapping {
        /* the address of the mapping, 0: none */
        uintptr_t address = 0;
        size_t bytes = 0;
        Mapping() = default;
        Mapping(const Mapping &) = delete;
        Mapping &operator=(const Mapping &) = delete;
        Mapping(Mapping &&other) noexcept
            : address(other.address), bytes(other.bytes)
        {
            other.address = 0;
            other.bytes = 0;
        }
        Mapping &operator=(Mapping &&other) noexcept;
        ~Mapping();
        void release();
    } mapped;
    bool map(int fd, size_t length);
    OwnedArray<uint32_t> physical_line_starts;
    struct PresumedLine {
        uint32_t physical_line, presumed_line;
        size_t name_offset; /* in presumed_names, NUL-terminated */
    };
    OwnedArray<PresumedLine> presumed_lines;
    OwnedArray<char> presumed_names;
    void take(OwnedArray<char> text, size_t length);
    void index_lines();
};

/* ---- diagnostics: [intro.compliance] ---------------------------------- */

/* DiagnosticId, and what each diagnostic is before the options and pragmas
   (DiagnosticNature): diagnostic-messages.h */

enum class DiagnosticSeverity : uint8_t {
    Ignored,
    Note,
    Remark,
    Warning,
    Error,
    Fatal
};
template <>
inline constexpr size_t enum_count<DiagnosticSeverity> =
    std::to_underlying(DiagnosticSeverity::Fatal) + 1;

/* an argument of a message: an integer, or text the message keeps a copy of
   (the lexer's spellings are often in a buffer it reuses) */
struct DiagnosticArgument {
    bool is_integer;
    uint8_t length;
    int64_t integer;
    char text[238];
};

/* [intro.defs] "diagnostic message: message belonging to an
   implementation-defined subset of the implementation's output messages" */
struct DiagnosticMessage {
    DiagnosticId id;
    DiagnosticSeverity severity;
    SourceLocation location;
    uint8_t argument_count = 0;
    DiagnosticArgument arguments[4];

    DiagnosticMessage &operator<<(int64_t value);
    DiagnosticMessage &operator<<(int value)
    {
        return *this << static_cast<int64_t>(value);
    }
    DiagnosticMessage &text(const char *text, size_t length);
    DiagnosticMessage &operator<<(const char *text);
};

/* a -W group named by an option, a pragma or a diagnostic */
struct WarningGroup {
    std::string_view name;
    /* its row of diagnostic_groups; none: "everything", or no group of
       clang's */
    Optional<uint16_t> row;
};

/* how the command line maps diagnostics to severities (clang's -W, -pedantic) */
struct DiagnosticOptions {
    bool pedantic = false, pedantic_errors = false, warnings_as_errors = false,
         no_warnings = false;
    /* a diag::WarningChoice, its group looked up */
    struct GroupSetting {
        WarningGroup group;
        diag::WarningState state;
    };
    OwnedArray<GroupSetting> group_settings; /* in order */
    /* the next of the command's choices */
    void add(const diag::WarningChoice &choice);
    DiagnosticSeverity severity(DiagnosticId id) const;
    /* outcome: what group_outcome keeps of it */
    DiagnosticSeverity severity(const DiagnosticNature &d,
                                uint8_t &outcome) const;

    /* per diagnostic, what group_settings make of its default severity
       (0: not computed yet); add clears it.  severity runs for every
       diagnostic checked, and walking the group graph for each -W option
       was half of V8's compile time */
    mutable EnumArray<DiagnosticId, uint8_t> group_outcome = {};
};

/* where diagnostic messages go: [intro.compliance]/2.2 "a conforming
   implementation shall issue at least one diagnostic message" */
class DiagnosticConsumer
{
  public:
    explicit DiagnosticConsumer(const DiagnosticOptions &options)
        : options(options)
    {
    }
    const DiagnosticOptions &options;
    /* where locations are: one file, or a translation unit's files */
    Optional<const SourceFile &> file;
    Optional<const SourceFiles &> files;
    /* added to each location issued: a lexer's locations are offsets in its
       file, which source_files places in the translation unit's */
    SourceLocation location_base = 0;
    OwnedArray<DiagnosticMessage> messages;
    size_t error_count = 0, warning_count = 0, fatal_count = 0;
    /* while positive, issue() discards: the lexer looks ahead without consuming */
    unsigned suppressed = 0;

    /* #pragma clang diagnostic ([ext.gnu], ext/gnu/pragma-diagnostic.cpp):
       the severity of a -W group from here on; false if there is no such
       group */
    bool map_group(const char *group, DiagnosticSeverity severity);
    /* the severity a diagnostic issued now would have */
    DiagnosticSeverity severity_now(DiagnosticId id) const;
    /* the severity of a diagnostic about a token: the #pragma diagnostic
       state before it, as clang's by source location, though analysis of a
       function body or an initializer comes after the preprocessor has read
       the pragmas that follow it (stamp_mapping_events) */
    DiagnosticSeverity severity_at_token(DiagnosticId id, uint32_t token) const;
    /* ... of one that has no DiagnosticId (sema's warnings) */
    DiagnosticSeverity severity_at_token(const DiagnosticNature &d,
                                         uint32_t token) const;
    /* the pragmas read since the last call came before token `token`, the
       next one made */
    void stamp_mapping_events(uint32_t token);
    /* clang issues no warning, extension or -Werror-promoted one in a system
       header: true when issue() would drop this diagnostic for that reason */
    bool system_header_suppressed(DiagnosticId id,
                                  SourceLocation location) const;
    /* a diagnostic with the severity it had when the condition for it was
       met (clang's -Wunused-macros, decided at the #define) */
    DiagnosticMessage &issue_as(DiagnosticId id, SourceLocation location,
                                DiagnosticSeverity severity);
    void share_from(const DiagnosticConsumer &base)
    {
        mappings.clone_from(base.mappings);
        mapping_pushes.clone_from(base.mapping_pushes);
        mappings_version++;
    }
    void push_mappings();
    bool pop_mappings();
    /* the messages from the first count on taken back, as if never
       issued */
    void discard_since(size_t count);

    /* a diagnostic message to which the caller adds the arguments; a
       message that maps to "ignored" is discarded when the next is issued */
    DiagnosticMessage &issue(DiagnosticId id, SourceLocation location);
    /* file:line:column: severity: text, as clang prints it */
    void render(const DiagnosticMessage &message, common::Buffer *out) const;

  private:
    DiagnosticMessage discarded;
    struct GroupMapping {
        WarningGroup group;
        DiagnosticSeverity severity;
    };
    OwnedArray<GroupMapping> mappings;
    OwnedArray<uint32_t> mapping_pushes;
    /* each #pragma diagnostic in the order read,
       and the mappings before the first, which severity_at replays them on */
    struct MappingEvent {
        uint32_t token; /* the first token after it; UINT32_MAX until known */
        enum class Op : uint8_t { Map, Push, Pop } op;
        GroupMapping mapping;
    };
    OwnedArray<MappingEvent> mapping_events;
    OwnedArray<GroupMapping> mappings_before_events;
    OwnedArray<uint32_t> pushes_before_events;
    void record_mapping_event(MappingEvent::Op op, const GroupMapping &mapping);
    /* the severity the options gave, as the #pragma diagnostic mappings in
       effect change it */
    DiagnosticSeverity
    mapped_severity(const DiagnosticNature &d, DiagnosticSeverity severity,
                    const OwnedArray<GroupMapping> &in_effect) const;
    /* whether a pragma was read after token `token` */
    bool mapped_after(uint32_t token) const;
    /* how many of mapping_events came before token `token` */
    uint32_t events_before(uint32_t token) const;
    /* the mappings in effect at it */
    void mappings_at(uint32_t token, OwnedArray<GroupMapping> &replayed) const;
    /* severity_now's answer per diagnostic, valid while mappings_version
       is the version it was found at (0: none): the answer changes only
       when a #pragma diagnostic maps a group or a pop drops mappings, and
       walking the groups of every mapping per check was a share of V8's
       headers, which push and pop around much of their code */
    uint32_t mappings_version = 1;
    mutable EnumArray<DiagnosticId, uint32_t> severity_found_at = {};
    mutable EnumArray<DiagnosticId, DiagnosticSeverity> severity_found = {};
    /* severity_at_token's last answers, by group: of a token after `events`
       of the mapping_events (UINT32_MAX: no answer) */
    struct SeverityAt {
        DiagnosticNature nature{};
        uint32_t events = UINT32_MAX;
        DiagnosticSeverity severity{};
    };
    mutable std::array<SeverityAt, 64> severities_at = {};
};

const char *diagnostic_group(DiagnosticId id);
/* whether -W<name> names a warning group (clang's __has_warning) */
bool diagnostic_group_exists(const char *name);
/* clang's format with the arguments substituted */
void diagnostic_text(const DiagnosticMessage &message, common::Buffer *out);

/* ---- [lex.pptoken] ----------------------------------------------------- */

enum class PreprocessingTokenKind : uint8_t {
    HeaderName,
    ImportKeyword,
    ModuleKeyword,
    ExportKeyword,
    Identifier,
    PpNumber,
    CharacterLiteral,
    UserDefinedCharacterLiteral,
    StringLiteral,
    UserDefinedStringLiteral,
    PreprocessingOpOrPunc,
    /* "each non-white-space character that cannot be one of the above" */
    OtherCharacter,
    /* [cpp.concat]/2: "a placemarker preprocessing token", which "exist[s]
       only within translation phase 4" */
    Placemarker,
    /* not preprocessing tokens; returned only when asked for
       ([lex.phases]/1.3 leaves retaining white space unspecified) */
    WhiteSpace,
    Comment,
    EndOfFile,
};

/* [lex.ccon]/1, [lex.string]: encoding-prefix */
enum class EncodingPrefix : uint8_t { None, U8, Utf16, U, L };
template <>
inline constexpr size_t enum_count<EncodingPrefix> =
    std::to_underlying(EncodingPrefix::L) + 1;

/* [lex.operators]: preprocessing-op-or-punc, PreprocessingOpOrPunc, in the
   order of the grammar: operator-or-punctuator.h */

struct PreprocessingToken {
    PreprocessingTokenKind kind = PreprocessingTokenKind::EndOfFile;
    /* the first preprocessing token on its logical source line ([cpp.pre]/1) */
    bool at_start_of_line = false;
    /* preceded by white space ([cpp.stringize]/2) */
    bool after_white_space = false;
    /* the physical characters differ from the spelling: a splice
       ([lex.phases]/1.2) or a trigraph ([lex.phases]/1.1) lies inside */
    bool spelling_differs = false;
    /* [lex.string]/1: "A string-literal that has an R in the prefix is a raw
       string literal" */
    bool raw = false;
    /* [cpp.rescan]/3: a macro name that was not replaced because it named
       the macro being replaced: "no longer available for further
       replacement" */
    bool not_replaceable = false;
    EncodingPrefix prefix = EncodingPrefix::None;
    PreprocessingOpOrPunc op_or_punc = PreprocessingOpOrPunc::Count;
    SourceLocation location = 0; /* the first physical character */
    uint32_t extent = 0;         /* the number of physical characters */
    /* phase 4: where the macro invocation that produced the token is, the
       name of the outermost one (0: the token is not from a macro) */
    SourceLocation expansion = 0;
    union {
        /* [lex.ext]: a literal's: where the ud-suffix starts in the physical
           characters (0: none) */
        uint32_t ud_suffix_offset = 0;
        /* an identifier's: its number in the preprocessor's table plus one,
           0 when not known (set when the token is read from its file, so
           that phases 4 and 7 do not look its spelling up again; an
           identifier has no ud-suffix, and token stays 40 bytes) */
        uint32_t identifier;
    };
};

struct LexerOptions {
    /* return white space and comments as tokens (clang's -dump-raw-tokens) */
    bool retain_white_space = false, retain_comments = false;
    /* the input is phase 4's output (clang's -x c++-cpp-output, a .ii
       file): clang's extensions to white space are off */
    bool preprocessed_input = false;
};

/* ---- [lex.token], phase 7 --------------------------------------------- */

/* [basic.fundamental]: the fundamental types, FundamentalType:
   fundamental-types.h */

/* [ext:clang_bit_int]: a _BitInt(N) of sema's is a value past Count that
   holds its width and signedness, so that what asks a type's width is
   answered like any other's (the old front end has BitPreciseInt) */
constexpr FundamentalType bit_int_type(unsigned width, bool is_unsigned)
{
    return static_cast<FundamentalType>(
        static_cast<unsigned>(FundamentalType::Count) + 2 * width +
        static_cast<unsigned>(is_unsigned));
}
constexpr bool is_bit_int(FundamentalType type)
{
    return type > FundamentalType::Count;
}
constexpr unsigned bit_int_width(FundamentalType type)
{
    return (static_cast<unsigned>(type) -
            static_cast<unsigned>(FundamentalType::Count)) /
           2;
}
constexpr bool bit_int_is_unsigned(FundamentalType type)
{
    return ((static_cast<unsigned>(type) -
             static_cast<unsigned>(FundamentalType::Count)) &
            1) != 0;
}

const char *fundamental_type_name(FundamentalType type);
unsigned fundamental_type_width(const ImplementationDefinedBehavior &behavior,
                                FundamentalType type);
bool fundamental_type_is_signed(const ImplementationDefinedBehavior &behavior,
                                FundamentalType type);

/* [lex.token]/1: "There are five kinds of tokens: identifiers, keywords,
   literals, operators, and other separators." */
enum class TokenKind : uint8_t {
    Identifier,
    Keyword,
    Literal,
    OperatorOrPunctuator,
    /* [lex.pptoken]/1 is violated: the preprocessing token has none of the forms */
    Invalid,
    EndOfFile,
};

/* [lex.literal.kinds]/1 */
enum class LiteralKind : uint8_t {
    None,
    IntegerLiteral,
    CharacterLiteral,
    FloatingPointLiteral,
    StringLiteral,
    BooleanLiteral,
    PointerLiteral,
    UserDefinedLiteral,
};

/* the value of a literal, kept apart from its token: few of a translation
   unit's tokens have one */
struct LiteralValue {
    /* the value of an integer, character or boolean literal */
    uint64_t value = 0;
    /* the bits of a floating-point literal's value in its format
       (binary16/32/64/128) */
    uint64_t floating_bits_low = 0, floating_bits_high = 0;
    /* a long double literal whose value in the target's format a double
       holds: that double's bits */
    uint64_t long_double_bits = 0;
    bool long_double_in_double = false;
    /* any other long double literal: its value, rounded to nearest even to
       a double and to a float, as the bits of those formats ([conv.double]/1:
       a floating conversion of a long double constant) */
    uint64_t long_double_to_double_bits = 0;
    uint32_t long_double_to_float_bits = 0;
    /* the same literal's exact value as binary128 bits (a __float128's
       own bits; x87's are made from them) */
    uint64_t wide_bits_low = 0, wide_bits_high = 0;
    /* a string literal: its code units in lexer::string_code_units(),
       without the terminating '\0' of [lex.string]/12 */
    uint32_t string_offset = 0, string_length = 0;
    /* a user-defined literal's preprocessing_token::ud_suffix_offset */
    uint32_t ud_suffix_offset = 0;
};
inline constexpr LiteralValue no_literal_value = {};

struct Token {
    /* Bit-fields, 16 bytes together.  One declared as a byte does not cross
       a byte, so each line of four below fills a byte, and the last two a
       word. */
    TokenKind kind : 3 = TokenKind::EndOfFile;
    LiteralKind literal : 3 = LiteralKind::None;
    /* the literal's value is the one lexer::value_of() gives */
    bool value_known : 1 = false;
    /* token_stream::name_token gave it a name (token_stream::named) */
    bool named : 1 = false;

    /* of a literal (type()): a byte's bit-field, which MSVC packs with the
       others, where FundamentalType's two bytes would not be */
    uint8_t literal_type_bits : 5 = static_cast<uint8_t>(FundamentalType::None);
    EncodingPrefix prefix : 3 = EncodingPrefix::None;

    PreprocessingOpOrPunc op_or_punc : 6 = PreprocessingOpOrPunc::Count;
    /* its preprocessing tokens are kept apart (token_stream::kept) */
    bool kept : 1 = false;
    /* of the preprocessing token it came from (preprocessing_token) */
    bool at_start_of_line : 1 = false;

    PreprocessingTokenKind preprocessing_kind : 5 =
        PreprocessingTokenKind::EndOfFile;
    bool after_white_space : 1 = false;
    bool spelling_differs : 1 = false;
    bool raw : 1 = false;

    uint32_t extent : 22 = 0;    /* the number of physical characters */
    int32_t keyword : 10 = -1;   /* index in the keyword table ([lex.key]) */
    SourceLocation location = 0; /* the first physical character */
    union {
        /* which literal_value of the lexer that converted the token is its
           value, counted from 1 (0: none) */
        uint32_t value_index = 0;
        /* an identifier's number in the preprocessor's table plus one, 0
           when not known yet (preprocessing_token::identifier) */
        uint32_t identifier;
    };
    FundamentalType type() const
    {
        return static_cast<FundamentalType>(literal_type_bits);
    }
    void set_type(FundamentalType of)
    {
        literal_type_bits = static_cast<uint8_t>(of);
    }
    /* the preprocessing token's own fields */
    void take(const PreprocessingToken &pp)
    {
        at_start_of_line = pp.at_start_of_line;
        after_white_space = pp.after_white_space;
        spelling_differs = pp.spelling_differs;
        raw = pp.raw;
        prefix = pp.prefix;
        preprocessing_kind = pp.kind;
        location = pp.location;
        extent = pp.extent;
    }
};
/* one per token of the translation unit (it was 80 bytes with the literal's
   value in it, 40 with its whole preprocessing token; the expansion is the
   token stream's, a ud-suffix's offset the literal value's) */
static_assert(sizeof(Token) == 16, "token changed size");

/* OPTIMIZATION: headers repeat the same literals (1.0, 0.5, 1e-6); the last
   rounding of each short spelling and format is kept, so most literals skip
   the exact decimal conversion.  One per translation unit (source_files),
   used by its converting lexer. */
struct RoundedLiterals {
    struct Slot {
        common::UInt128 bits;
        int fraction_bits;
        uint8_t length;
        std::array<char, 47> spelling;
    };
    std::array<Slot, 256> slots;
};

/* [lex.phases]/1.3: decomposes a source file into preprocessing tokens */
/* where the converter reads the spellings of the preprocessing tokens it
   was handed: this front end's files, or the C preprocessor's tokens */
struct SpellingSource {
    const PreprocessingToken *pieces = {};
    Optional<const pp::CxxToken &> c_first; /* the one pieces[0] stands for */
};

class Lexer
{
  public:
    Lexer(const SourceFile &file, const ImplementationDefinedBehavior &behavior,
          DiagnosticConsumer &diagnostics, LexerOptions options = {});
    Lexer(const Lexer &) = delete;
    Lexer &operator=(const Lexer &) = delete;

    /* [lex.pptoken]/3: the next preprocessing token */
    PreprocessingToken next();
    /* [lex.pptoken]/3.3: the same, but a header-name is formed where one
       can be (after #include or import, or in a has-include-expression) */
    PreprocessingToken next_allowing_header_name();
    /* in a skipped group ([cpp.cond]/14), after a line's first token:
       moves to the line's new-line when nothing on the rest of the line
       can continue past it (a splice, a block comment, a raw string
       literal, a trigraph), and says whether it did */
    bool skip_rest_of_plain_line();
    /* lexing again from at, at the start of a line (a piece of scratch
       space, source_files::scratch_text) */
    void restart(uint32_t at);
    /* the spelling of a preprocessing token: its characters after phases 1
       and 2, reverted inside a raw string literal ([lex.pptoken]/3.1); with
       files set, the token's location is the translation unit's and its
       file may be another */
    size_t spelling(const PreprocessingToken &token, common::Buffer *out) const;
    size_t spelling_in_file(const PreprocessingToken &token,
                            common::Buffer *out) const;
    Optional<const SourceFiles &> files;
    /* the cache of the literals this lexer converts (none: not cached) */
    RoundedLiterals *rounded_literals = {};
    /* [lex.phases]/1.7: "Each preprocessing token is converted into a token" */
    Token convert(const PreprocessingToken &pp);
    /* the same for the C preprocessor's tokens: count string literals (or
       one token of another kind), their identifiers numbered in table */
    Token convert(const pp::CxxToken *pieces, size_t count,
                  IdentifierTable &table);
    /* convert's keyword answer by identifier number (preprocessing_token::
       identifier): the keyword's index plus two, 1 for none, 0 not yet
       asked */
    OwnedArray<int16_t> keyword_by_identifier;
    /* the keywords that are literals ([lex.bool], [lex.nullptr], GNU's
       __null): their indexes in the keyword table */
    int true_keyword = 0, false_keyword = 0, nullptr_keyword = 0,
        null_keyword = 0, microsoft_nullptr_keyword = 0;
    /* [lex.phases]/1.5-1.6: adjacent string-literal preprocessing tokens
       (user-defined ones too) concatenated into one token */
    Token convert_string_literals(const PreprocessingToken *pieces,
                                  size_t count);

    /* ... into out, a default token */
    void convert_into(Token &out, const pp::CxxToken *pieces, size_t count,
                      IdentifierTable &table);

    /* ... where c is a token whose kind alone says what it is; else one of
       kind EndOfFile.  (OPTIMIZATION: by value, in two registers: it was
       written by fields and read whole, for which the reader waited) */
    Token convert_plain(const pp::CxxToken &c, IdentifierTable &table);
    Token convert_plain(const pp::CxxFileToken &c, IdentifierTable &table);

  private:
    Token convert_written(const pp::Ptok &t, IdentifierTable &table);
    Token convert_from(const PreprocessingToken &pp,
                       const SpellingSource &source);
    void convert_from_into(Token &out, const PreprocessingToken &pp,
                           const SpellingSource &source);
    Token concatenate(const SpellingSource &source, size_t count);
    void spelled(const SpellingSource &source, size_t k,
                 common::Buffer *out) const;

  public:
    const SourceFile &file;
    const ImplementationDefinedBehavior &behavior;
    DiagnosticConsumer &diagnostics;
    const LexerOptions options;

    /* the implementation, one file per subclause */
    /*
 * [lex.phases]/1.1-1.2 as one step: a character of a logical source line and
 * the number of physical source file characters it was made of: more than one
 * for a trigraph, or when splices come before it.
 */
    struct TranslationCharacter {
        unsigned char character;
        uint32_t extent;
    };
    TranslationCharacter peek(uint32_t at) const;
    TranslationCharacter read(uint32_t at);
    void diagnose_ignored_trigraph(uint32_t at);
    uint32_t scan_universal_character_name(uint32_t at, uint32_t *code_point,
                                           bool issue);
    uint32_t scan_identifier(uint32_t at, bool *spelling_differs);
    uint32_t scan_comment(uint32_t at);
    uint32_t scan_pp_number(uint32_t at, bool *spelling_differs);
    uint32_t scan_preprocessing_op_or_punc(uint32_t at,
                                           PreprocessingOpOrPunc *op,
                                           bool *spelling_differs);
    uint32_t scan_character_or_string_literal(uint32_t at,
                                              PreprocessingToken &token);
    uint32_t scan_raw_string(uint32_t quote, PreprocessingToken &token,
                             bool *ok);
    uint32_t scan_header_name(uint32_t at, bool *ok);
    uint32_t scan_ud_suffix(uint32_t at, PreprocessingToken &token);
    bool is_identifier_start(uint32_t code_point) const;
    bool is_identifier_continue(uint32_t code_point) const;
    bool accept_extended_identifier_character(uint32_t code_point, bool first,
                                              SourceLocation at,
                                              bool written_in_utf8);
    void check_extended_characters(const char *spelling, size_t n,
                                   SourceLocation at);
    /* the meaning of one c-char or s-char: a code unit (an escape-sequence) or a
   code point the encoding turns into code units */
    struct CChar {
        uint32_t value = 0;
        bool is_code_point = false;
        /* bytes that are not UTF-8: value is the byte */
        bool invalid_encoding = false;
        bool error = false;
    };
    CChar evaluate_c_char(const char *spelling, size_t n, size_t *i,
                          SourceLocation at, EncodingPrefix prefix);
    void convert_character_literal(const char *spelling, size_t length,
                                   Token &out);
    /* the token's literal value, added if it has none */
    LiteralValue &own_value(Token &out);
    bool append_string_literal_piece(const char *spelling, size_t length,
                                     const PreprocessingToken &piece,
                                     EncodingPrefix prefix);
    /* [lex.string]: the code units of the string literals converted so far */
    const uint32_t *string_code_units() const
    {
        return code_units.data();
    }
    /* the code units of `length` characters of text the front end makes
       itself (a source location's names): the first one's index */
    uint32_t add_code_units(const char *text, size_t length)
    {
        auto first = code_units.size();
        for (size_t i = 0; i < length; i++)
            code_units.append(static_cast<uint8_t>(text[i]));
        return first;
    }
    /* the value of a literal this lexer converted: until the next convert */
    const LiteralValue &value_of(const Token &t) const
    {
        if (!t.value_index)
            return no_literal_value;
        return values[t.value_index - 1];
    }
    void share_from(const Lexer &base)
    {
        code_units.clone_from(base.code_units);
        values.clone_from(base.values);
    }
    /* a pp-number read by the grammars of [lex.icon] and [lex.fcon] */
    struct PpNumberAnalysis {
        const char *spelling = "";
        size_t length = 0;
        /* [lex.icon]/1 Table 7: the base N of the digits (10 for a decimal
       floating-point-literal, 16 for a hexadecimal one) */
        unsigned base = 10;
        /* the digits without the prefix: [digits_begin, suffix_begin) */
        size_t digits_begin = 0, suffix_begin = 0;
        bool period = false, exponent = false, floating = false;
        /* integer-suffix and floating-point-suffix, and clang's extensions */
        bool unsigned_suffix = false, long_suffix = false,
             long_long_suffix = false;
        bool size_suffix = false, float_suffix = false, float16_suffix = false;
        bool quad_suffix = false; /* [ext:gnu_float128] q or Q: __float128 */
        bool imaginary = false, bit_precise_suffix = false;
        uint8_t microsoft_integer_bits = 0;
        /* [lex.ext]: the suffix is a ud-suffix */
        bool ud_suffix = false;
        bool error = false;
    };
    bool analyze_pp_number(const char *spelling, size_t n, SourceLocation at,
                           PpNumberAnalysis &a);
    void convert_integer_literal(const PpNumberAnalysis &a, Token &out);
    void convert_floating_point_literal(const PpNumberAnalysis &a, Token &out);

  private:
    PreprocessingToken lex(bool header_name_permitted);
    void append_code_unit(uint32_t unit);
    void append_encoded(uint32_t code_point, EncodingPrefix prefix);
    OwnedArray<uint32_t> code_units;
    /* a new value for a literal being converted, all zeros */
    LiteralValue &add_value(Token &out);
    OwnedArray<LiteralValue> values;
    /* the value_index of the small integers met so far, 0: not yet */
    std::array<uint32_t, 256> small_values = {};
    uint32_t position = 0;
    bool at_start_of_line = true, after_white_space = false;
    /* where the previous preprocessing token ended, and whether it was an
       identifier: a character that cannot continue it is diagnosed so */
    uint32_t previous_end = UINT32_MAX;
    bool previous_identifier = false;
};

const char *preprocessing_op_or_punc_spelling(PreprocessingOpOrPunc op);
PreprocessingOpOrPunc
preprocessing_op_or_punc_primary(PreprocessingOpOrPunc op);
/* clang's token names (tok::getTokenName), for comparisons with clang's
   -dump-raw-tokens (preprocessing tokens) and -dump-tokens (tokens) */
const char *clang_token_name(const Lexer &l, const PreprocessingToken &token);
const char *clang_token_name(const Lexer &l, const Token &token);

/* ---- [lex.separate]/1: the source files of a translation unit ---------- */

/* [ext:gnu_pragmas] #pragma GCC visibility push(VALUE) */
enum class PragmaVisibility : uint8_t { None, Default, Protected, Hidden };

struct VisibilityPragma {
    PragmaVisibility value = PragmaVisibility::None;
    /* the number of the push that began the region, from 1 (0: none) */
    uint32_t push = 0;
};

/* [ext:gnu_pragmas] "#pragma weak name", "#pragma weak name = other" or
   "#pragma redefine_extname name other"; the names as
   TokenStream::identifier's, other 0 for none */
struct SymbolPragma {
    uint32_t name = 0;
    uint32_t other = 0;
    SourceLocation at;
    bool weak = false;
    /* what it is of: "weak name = other" is of other, which name is an
       alias of */
    uint32_t subject() const
    {
        if (weak && other)
            return other;
        return name;
    }
};

/* the symbol pragmas whose names are not declared yet: asked for each
   function and variable declared, so by a mark per name */
class WaitingSymbolPragmas
{
  public:
    void append(const SymbolPragma &pragma)
    {
        waiting.append(pragma);
        marked.resize_zeroed(size_t{pragma.subject()} + 1);
        marked[pragma.subject()] = 1;
    }
    bool wait_for(uint32_t name) const
    {
        return name < marked.size() && marked[name];
    }
    /* none waits for `name` any more */
    void remove(uint32_t name)
    {
        size_t kept = 0;
        for (const SymbolPragma &pragma : waiting)
            if (pragma.subject() != name)
                waiting[kept++] = pragma;
        waiting.resize(kept);
        marked[name] = 0;
    }
    bool empty() const
    {
        return waiting.empty();
    }
    const SymbolPragma *begin() const
    {
        return waiting.begin();
    }
    const SymbolPragma *end() const
    {
        return waiting.end();
    }

  private:
    OwnedArray<SymbolPragma> waiting;
    OwnedArray<uint8_t> marked;
};

/* the pragmas that change the layout of the classes defined under them */
struct LayoutPragmas {
    /* #pragma pack's value (1, 2, 4, 8, 16), 0 none */
    uint8_t alignment_limit = 0;
    /* #pragma vtordisp's: 0, 1 or 2; 3, none, does what 1 does */
    uint8_t displacement = 3;
    /* one that analysis has no rules for: ms_struct on, options align */
    bool unknown = false;
    /* Microsoft's init_seg: the variables after it are initialized before or
       after the others, or by the program itself */
    bool initializer_segment = false;
    friend bool operator==(const LayoutPragmas &,
                           const LayoutPragmas &) = default;
};

/*
 * [lex.separate]/1: "A source file together with all the headers and source
 * files included via the preprocessing directive #include, less any source
 * lines skipped by any of the conditional inclusion preprocessing directives,
 * is called a translation unit."  Each source file read, and each piece of
 * text phase 4 makes ([cpp.stringize], [cpp.concat], __LINE__: clang's
 * "scratch space"), gets a range of one space of source_locations, so that a
 * location also names its file.  Location 0 is no place.  Each file has its
 * own lexer, whose locations are offsets in the file; next() moves them into
 * the translation unit's space.
 */
class SourceFiles
{
  public:
    /* when set, the translation unit's locations are the C preprocessor's,
       and position and in_system_header ask it */
    Optional<const pp::Context &> c_preprocessor;
    struct Entry {
        Entry(const ImplementationDefinedBehavior &behavior,
              DiagnosticConsumer &diagnostics, LexerOptions options)
            : lex(file, behavior, diagnostics, options)
        {
        }
        SourceFile file;
        Lexer lex;
        OwnedString name;
        SourceLocation base = 0;
        uint32_t index = 0;
        /* text made by phase 4, not read from a file */
        bool scratch = false;
        /* found in a system directory, or #pragma GCC system_header: clang
           issues no warnings there */
        bool system_header = false;
        /* the translation unit's main source file ([lex.phases]/1) */
        bool main = false;
        /* with c_preprocessor, a copy of a #pragma's text: where it is in
           the preprocessor's locations, 0 if none; exact: character for
           character */
        SourceLocation c_origin = 0;
        bool c_origin_exact = false;
    };
    /* with c_preprocessor, locations of this class's own texts start here,
       above the preprocessor's */
    static constexpr SourceLocation OWN_LOCATIONS = 0x80000000u;
    void use_c_preprocessor(const pp::Context &p)
    {
        c_preprocessor = p;
        next_base = OWN_LOCATIONS;
    }
    /* after share_from: p continues the prefix's preprocessor, the locations
       of this class's own texts going on where they were */
    void share_c_preprocessor(const pp::Context &p)
    {
        c_preprocessor = p;
    }
    /* location as the C preprocessor names it */
    SourceLocation c_location(SourceLocation location) const;
    /* where the #include of the file that has `location` is, by the C
       preprocessor (0: the file was not included, or there is none) */
    SourceLocation included_from(SourceLocation location) const;

    SourceFiles(const ImplementationDefinedBehavior &behavior,
                DiagnosticConsumer &diagnostics);
    SourceFiles(const SourceFiles &) = delete;
    SourceFiles &operator=(const SourceFiles &) = delete;
    /* HU3: share immutable prefix source files read-only across threads */
    void share_from(const SourceFiles &base);

    /* text appended to the scratch space, its lexer at the text
       ([cpp.concat], [cpp.stringize]: clang's "scratch space") */
    Entry &scratch_text(const char *text, size_t length);
    /* the source file at path, or none if it cannot be read */
    Optional<Entry &> open(const char *path);
    Optional<Entry &> open(const char *path, LexerOptions options);
    /* where relative paths are read from (the client's directory in a
       server), or "": the process's.  Names stay as written. */
    const char *directory = "";
    /* path as the filesystem is to see it: itself, or in storage */
    const char *on_disk(const char *path, OwnedBuffer &storage) const;
    /* the options of the files open() reads */
    LexerOptions file_options;
    /* a pragma that changes the floating-point environment or its
       evaluation was seen (#pragma STDC, float_control, fenv_access,
       clang fp): a known FENV_ROUND mode is folded with that rounding,
       anything else leaves floating-point values unknown */
    enum class FloatingRoundingMode : uint8_t {
        Default,
        Tonearest,
        Downward,
        Upward,
        Towardzero,
        Unknown,
    };
    FloatingRoundingMode floating_point_pragma = FloatingRoundingMode::Default;
    /* one ran: it may be off again, after float_control(pop) */
    bool floating_point_pragma_seen = false;
    /* what float_control(push) saved */
    OwnedArray<FloatingRoundingMode> floating_point_pragma_stack;
    /* the pragmas in effect here that change the layout of classes.  The
       preprocessor keeps the state (layout_pragma_directive); the token
       stream records where it changes. */
    LayoutPragmas layout_pragma;
    /* #pragma pack's value (1, 2, 4, 8, 16), 0 none, 255 another */
    uint8_t pack_pragma = 0;
    /* what #pragma vtordisp(push, N) put away */
    OwnedArray<uint8_t> displacement_stack;
    bool ms_struct_pragma = false;
    bool other_layout_pragma = false;
    OwnedArray<uint8_t> pack_stack;
    /* the label of each entry: 0 none, else 1 + the offset of its spelling in
       pack_label_names (NUL-terminated strings, equal spellings once) */
    OwnedArray<uint32_t> pack_labels;
    OwnedBuffer pack_label_names;
    /* [ext:clang_pragma_attribute] the target("...") strings of the pragmas
       in effect: NUL-terminated strings in target_strings, target_pragma the
       offset plus one of the current one (0: none), target_stack the ones
       the open pushes replaced */
    OwnedBuffer target_strings;
    IdentifierTable identifiers;
    uint32_t target_pragma = 0;
    OwnedArray<uint32_t> target_stack;
    /* [ext:gnu_pragmas] #pragma GCC visibility: the one in effect,
       visibility_stack the ones the open pushes replaced */
    VisibilityPragma visibility_pragma;
    OwnedArray<VisibilityPragma> visibility_stack;
    uint32_t visibility_pushes = 0;
    /* one of the pragmas above is in effect, or pushed and not popped, or
       leaves its mark on the whole unit */
    bool pragmas_in_effect() const;
    /* what they have in effect, and what each open push would give back */
    uint64_t pragmas_hash() const;
    /* ... but the visibility, apart */
    uint64_t visibility_hash() const;
    /* [ext:gnu_pragmas] #pragma weak and redefine_extname, in order */
    OwnedArray<SymbolPragma> symbol_pragmas;
    /* text that is not a file: the predefined macros, the command line's,
       or a preprocessing token phase 4 spelled ("<scratch space>") */
    Entry &add_text(const char *name, const char *text, size_t length,
                    bool scratch, LexerOptions options = {});
    /* [lex.pptoken]/3: the next preprocessing token of a file, located in
       the translation unit */
    PreprocessingToken next(Entry &e, bool header_name_permitted = false);

    Optional<const Entry &> find(SourceLocation location) const;
    /* find's last answer: locations asked for come in runs */
    mutable size_t last_found = 0;
    /* whether the source at location is a system header's: its file is
       one, or a line marker's flag 3 made the lines after it one ([GNU cpp
       manual 9, Preprocessor Output]) */
    bool in_system_header(SourceLocation location) const;
    /* the file's name is part of what the unit is (pp::prefix_path_read) */
    void prefix_path_read(SourceLocation location) const;
    /* a diagnostic there goes by the pragmas (pp::prefix_diagnostics_read) */
    void prefix_diagnostics_read(SourceLocation location) const;
    /* pp::prefix_file_at: the path of the file `location` is in when it is
       one of those before a boundary, hidden from the unit until it
       includes them; else none */
    Optional<const char *> prefix_file(SourceLocation location) const;
    /* pp::prefix_declared_in_scope */
    void prefix_declared_in_scope(SourceLocation location) const;
    /* pp::prefix_section_at, pp::prefix_order */
    uint64_t prefix_section(SourceLocation location) const;
    uint64_t prefix_order(uint64_t section) const;
    /* not a header's nor the predefines' */
    bool in_main_file(SourceLocation location) const;
    /* a line marker at location, its flags 3 or not */
    void mark_system_header(SourceLocation location, bool system);
    Entry &operator[](size_t i)
    {
        return files[i];
    }
    uint32_t size() const
    {
        return base_count + files.size();
    }
    SourcePosition position(SourceLocation location) const;
    /* where a token's first character is: after any splices before it */
    SourceLocation first_character(const PreprocessingToken &token) const;
    size_t spelling(const PreprocessingToken &token, common::Buffer *out) const;
    /* phase 7 of tokens from any of the files ([lex.phases]/1.5-1.7) */
    Token convert(const PreprocessingToken &token);
    Token convert_string_literals(const PreprocessingToken *pieces,
                                  size_t count);
    /* ... of the C preprocessor's tokens */
    Token convert(const pp::CxxToken *pieces, size_t count)
    {
        return conversion.lex.convert(pieces, count, identifiers);
    }
    Token convert_plain(const pp::CxxToken &c)
    {
        return conversion.lex.convert_plain(c, identifiers);
    }
    Token convert_plain(const pp::CxxFileToken &c)
    {
        return conversion.lex.convert_plain(c, identifiers);
    }
    void convert_into(Token &out, const pp::CxxToken *pieces, size_t count)
    {
        conversion.lex.convert_into(out, pieces, count, identifiers);
    }
    const Lexer &phase7() const
    {
        return conversion.lex;
    }
    /* Lexer::add_code_units */
    uint32_t add_code_units(const char *text, size_t length)
    {
        return conversion.lex.add_code_units(text, length);
    }
    /* the value of a literal that convert() made a token of */
    const LiteralValue &value_of(const Token &t) const
    {
        return conversion.lex.value_of(t);
    }

    const ImplementationDefinedBehavior &behavior;
    DiagnosticConsumer &diagnostics;

  private:
    OwnedObjects<Entry> files;
    /* HU3: read-only shared prefix source files (never mutated by children) */
    Optional<const SourceFiles &> base_files;
    uint32_t base_count = 0;
    SourceLocation base_next_base = 0;
    mutable size_t last_base_found = 0;
    /* OPTIMIZATION: each file's base, in order, for find's search (an
       entry is large: its lexer) */
    OwnedArray<SourceLocation> bases;
    /* the scratch space the ## and # operators' pieces are appended to
       (scratch_text), its index in files + 1, 0 none yet */
    size_t scratch_space = 0;
    uint32_t scratch_capacity = 0;
    Entry conversion; /* an empty file: its lexer converts any file's tokens */
    RoundedLiterals rounded_literals{}; /* its floating-point literals' cache */
    SourceLocation next_base = 1;
    struct SystemMarker {
        SourceLocation from = 0;
        bool system = false;
    };
    OwnedArray<SystemMarker> system_markers;
    void place(Entry &e);
};

/* ---- [cpp]: preprocessing directives, translation phase 4 -------------- */

/* how the implementation-defined places of [cpp.include]/2-3 are given:
   clang's -iquote, -I, -isystem and -idirafter */
enum class IncludeSearch : uint8_t { Quote, Angled, System, After };

/* a function the preprocessor tells of something, called with its context
   (PreprocessorOptions::dependency, probe) */
template <typename... Arguments> struct PreprocessorHook {
    void (*call)(void *context, Arguments...);
    void *context;
    void operator()(Arguments... arguments) const
    {
        call(context, arguments...);
    }
};

// TODO: #2159 several fields are filled in and never read
struct PreprocessorOptions {
    struct IncludeDirectory {
        const char *path;
        IncludeSearch search;
    };
    OwnedArray<IncludeDirectory> include_directories;
    /* [ext.clang] clang_embed: --embed-dir=, where #embed also looks */
    OwnedArray<const char *> embed_directories;
    /* -D and -U, in command line order, as the #define and #undef lines of
       clang's "<command line>" file */
    OwnedArray<char> command_line;
    /* #define lines appended to "<built-in>" after the predefined macros:
       the target's and options' macros a driver computed (clang's
       InitPreprocessor) */
    OwnedArray<char> built_in;
    /* clang's -undef: of the predefined macros only those the standards
       name (__cplusplus, __STDC*), and the dynamic ones (__FILE__, ...) */
    bool predefined_macros = true;
    /* told of each file the translation unit depends on, as spelled, at
       every use of it: what is included (a skipped file too), embedded or
       found by __has_include */
    Optional<PreprocessorHook<const char *, bool>> dependency;
    /* the main file's bytes are main_text, not read from its path (standard
       input, a named pipe) */
    bool main_from_memory = false;
    const char *main_text = "";
    size_t main_length = 0;
    /* told of every path stat_file asks about, found or not */
    Optional<PreprocessorHook<const char *>> probe;
};

/* What the C++ front end keeps beside the C preprocessor (frontend/pp/, which
   preprocesses): the pragmas it acts on and the names of the identifiers. */
struct Preprocessor {
  public:
    /* a pragma the C preprocessor passed on, the text after #pragma, at
       origin there */
    void pragma_text(const char *text, size_t length, SourceLocation origin,
                     bool exact);
    Preprocessor(SourceFiles &files, const PreprocessorOptions &options)
        : files(files), options(options), behavior(files.behavior),
          diagnostics(files.diagnostics)
    {
    }
    Preprocessor(const Preprocessor &) = delete;
    Preprocessor &operator=(const Preprocessor &) = delete;

    SourceFiles &files;
    const PreprocessorOptions &options;
    const ImplementationDefinedBehavior &behavior;
    DiagnosticConsumer &diagnostics;

    /* the number of an identifier in files.identifiers */
    uint32_t identifier(const PreprocessingToken &token);
    uint32_t identifier(const char *spelling, size_t n)
    {
        return files.identifiers.intern(spelling, n);
    }

    /* ---- [cpp.pragma] */
    bool string_contents(const PreprocessingToken &token, OwnedBuffer &out);
    void floating_point_pragma_directive(const PreprocessingToken *tokens,
                                         size_t count);
    void layout_pragma_directive(const PreprocessingToken *tokens,
                                 size_t count);
    void attribute_pragma_directive(const PreprocessingToken *tokens,
                                    size_t count);
    void visibility_pragma_directive(const PreprocessingToken *tokens,
                                     size_t count);
    void symbol_pragma_directive(const PreprocessingToken *tokens,
                                 size_t count);
    void execute_pragma(const PreprocessingToken *tokens, size_t count,
                        SourceLocation at);
    void pragma_message(const PreprocessingToken *tokens, size_t count,
                        int kind);
    /* where the pragma's last token ends */
    SourceLocation pragma_end = 0;
    bool gnu_pragma(const PreprocessingToken *tokens, size_t count);
    void gnu_pragma_diagnostic(const PreprocessingToken *tokens, size_t count);
};

} // namespace cplusplus

#endif
