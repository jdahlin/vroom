#ifndef VCC_FRONTEND_ASSEMBLY_CONSTRAINT_H
#define VCC_FRONTEND_ASSEMBLY_CONSTRAINT_H
/*
 * assembly-constraint.h: [ext:gnu_asm_statements] which constraint strings an
 * asm statement's operands may have, for the C and the C++ front end: clang's
 * validateOutputConstraint and validateInputConstraint for x86-64 and arm64
 * ([impl.clang]: the letters are the ones it takes, tried one by one).
 */
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "host/int128.h"

namespace frontend
{

struct AssemblyConstraintLetters {
    /* a register or memory: what an output needs one of */
    const char *places;
    /* a constant, or what only an input has */
    const char *input_only;
    /* ... that an output may have beside a place */
    const char *constants;
    /* the names of two letters or more, places or constants */
    const char *names;
    /* the conditions of a flag output "=@cc<condition>" */
    const char *conditions;
};

inline constexpr AssemblyConstraintLetters x86_64_constraint_letters = {
    .places = "ADQRSVXabcdgklmoqrtuvxy<>",
    .input_only = "EFfp",
    .constants = "CGIJKLMNOZeins",
    .names = " Yi Yk Ym Yt Yz Y2 Ws jr jR ",
    .conditions = " a ae b be c e g ge l le o p s z na nae nb nbe nc ne ng "
                  "nge nl nle no np ns nz "};

/* (Ump and Umq are GCC's memory for a pair, which clang lacks) */
inline constexpr AssemblyConstraintLetters arm64_constraint_letters = {
    .places = "QSVXgmorwxyz<>",
    .input_only = "EFp",
    .constants = "IJKLMNYZin",
    .names = " Upa Uph Upl Uci Ucj Ump Umq ",
    .conditions = " eq ne cs hs cc lo mi pl vs vc hi ls ge lt gt le "};

/* whether the words of `list`, each between spaces, have the `length`
   characters at `word` */
inline bool assembly_word_is_listed(const char *list, const char *word,
                                    size_t length)
{
    std::array<char, 8> spaced = {' '};
    if (!length || length + 3 > spaced.size())
        return false;
    memcpy(&spaced[1], word, length);
    spaced[length + 1] = ' ';
    return strstr(list, spaced.data()) != nullptr;
}

/* the length of the name of several letters `text` begins with, 0 none */
inline size_t assembly_constraint_name(const AssemblyConstraintLetters &letters,
                                       const char *text)
{
    for (size_t length = 2; length <= 3; length++) {
        if (strlen(text) < length)
            break;
        if (assembly_word_is_listed(letters.names, text, length))
            return length;
    }
    return 0;
}

/* whether `constraint` is one the target has.  A matching constraint ("0",
   "[name]") is taken here whatever it names: the caller knows the outputs */
inline bool assembly_constraint_is_valid(bool x64, const char *constraint,
                                         bool output)
{
    const AssemblyConstraintLetters *letters = &arm64_constraint_letters;
    if (x64)
        letters = &x86_64_constraint_letters;
    if (output) {
        if (*constraint != '=' && *constraint != '+')
            return false;
        constraint++;
    }
    if (!*constraint)
        return false;
    bool place = false;
    for (const char *c = constraint; *c; c++) {
        if (output && !strncmp(c, "@cc", 3)) {
            size_t length = strcspn(c + 3, ",");
            if (!assembly_word_is_listed(letters->conditions, c + 3, length))
                return false;
            place = true;
            c += 2 + length;
        } else if (size_t length = assembly_constraint_name(*letters, c)) {
            place = true;
            c += length - 1;
        } else if (strchr(letters->places, *c)) {
            place = true;
        } else if (strchr(letters->constants, *c) || strchr(",?!*%", *c)) {
            continue;
        } else if (*c == '#') {
            /* (a comment, up to the next alternative) */
            c += strcspn(c, ",") - 1;
        } else if (output) {
            if (*c != '&')
                return false;
        } else if (*c == '[') {
            c = strchr(c, ']');
            if (!c)
                return false;
        } else if ((*c < '0' || *c > '9') && !strchr(letters->input_only, *c)) {
            return false;
        }
    }
    return place || !output;
}

/* what clang asks of the constant under `constraint`, where only an immediate
   satisfies it ([impl.clang]: setRequiresImmediate).  Of several letters the
   last decides the range; arm64's ranges are the lowering's to check */
struct AssemblyImmediate {
    bool required = false;
    int64_t least = INT64_MIN, most = INT64_MAX;
    /* x86-64's "L": the masks movzb, movzw and movl stand for */
    bool mask = false;

    /* the constant `value` of a type of `bits` bits: clang compares it as a
       signed number of that width (its "L" is -1 of an int), GCC as it is;
       what one of them takes is taken */
    bool admits(common::Int128 value, uint32_t bits) const
    {
        common::Int128 narrow = value;
        if (bits && bits <= 64) {
            const uint32_t unused = 64 - bits;
            narrow =
                static_cast<int64_t>(static_cast<uint64_t>(value) << unused) >>
                unused;
        }
        if (mask)
            return value == 0xff || value == 0xffff || value == 0xffffffff ||
                   narrow == -1;
        return (value >= least && value <= most) ||
               (narrow >= least && narrow <= most);
    }
};

inline AssemblyImmediate assembly_immediate(bool x64, const char *constraint)
{
    struct Range {
        char letter;
        int64_t least, most;
    };
    static constexpr auto x86_64_ranges =
        std::to_array<Range>({{.letter = 'I', .least = 0, .most = 31},
                              {.letter = 'J', .least = 0, .most = 63},
                              {.letter = 'K', .least = -128, .most = 127},
                              {.letter = 'M', .least = 0, .most = 3},
                              {.letter = 'N', .least = 0, .most = 255},
                              {.letter = 'O', .least = 0, .most = 127}});
    AssemblyImmediate wanted;
    const char *immediates = "nIJKLMNYZ";
    const char *others = "QSVXgmorwxyz<>[0123456789U";
    if (x64) {
        immediates = "nIJKLMNOG";
        others = "ADQRSVXabcdgklmoqrtuvxyfpYW<>[0123456789";
    }
    if (strpbrk(constraint, others))
        return wanted;
    for (const char *c = constraint; *c; c++) {
        if (!strchr(immediates, *c))
            continue;
        wanted.required = true;
        if (!x64 || *c == 'n' || *c == 'G')
            continue;
        wanted.mask = *c == 'L';
        for (const auto &range : x86_64_ranges)
            if (range.letter == *c) {
                wanted.least = range.least;
                wanted.most = range.most;
            }
    }
    return wanted;
}

/* what a tied input and its output are to clang's check of the two */
enum class AssemblyDomain : uint8_t { Integer, Floating, Other };

struct AssemblyTied {
    AssemblyDomain domain = AssemblyDomain::Other;
    uint64_t size = 0;
    /* the template prints the operand */
    bool printed = false;
};

enum class AssemblyTie : uint8_t { Valid, Mismatch, Impossible };

/* whether `input`, of another type than `output`, may be tied to it: the
   same bytes, or the narrower one is extended and the template does not show
   it; an output that is no number (a class, an array, a vector, a scoped
   enumeration) is in a register an integer of its size ([impl.clang]) */
inline AssemblyTie assembly_tie(const AssemblyTied &input,
                                const AssemblyTied &output,
                                bool output_in_register, bool input_constant)
{
    AssemblyDomain to = output.domain;
    if (output.domain == AssemblyDomain::Other && output_in_register &&
        input.domain == AssemblyDomain::Integer) {
        if (output.size != 1 && output.size != 2 && output.size != 4 &&
            output.size != 8)
            return AssemblyTie::Impossible;
        to = AssemblyDomain::Integer;
    }
    if (input.domain != to || input.domain == AssemblyDomain::Other)
        return AssemblyTie::Mismatch;
    if (input.size == output.size)
        return AssemblyTie::Valid;
    bool narrower_printed = input.printed;
    if (output.size < input.size)
        narrower_printed = output.printed;
    if (!narrower_printed && output_in_register)
        return AssemblyTie::Valid;
    if (input.domain == AssemblyDomain::Integer && !input.printed &&
        input_constant)
        return AssemblyTie::Valid;
    return AssemblyTie::Mismatch;
}

/* a "%" of an extended asm's template that names an operand, or that is none
   ([impl.clang]: GCCAsmStmt::AnalyzeAsmString) */
enum class AssemblyFault : uint8_t { None, Escape, Unterminated, Empty };

struct AssemblyReference {
    AssemblyFault fault = AssemblyFault::None;
    /* %[name]: the name's characters; none: a number */
    const char *name = nullptr;
    size_t length = 0;
    uint32_t number = 0;
};

/* the next reference at or after `text`, which moves behind it; false at the
   end */
inline bool assembly_reference_next(const char *&text,
                                    AssemblyReference &reference)
{
    reference = {};
    for (;;) {
        text += strcspn(text, "%");
        if (!*text)
            return false;
        text++;
        if (!*text || !strchr("%={}", *text))
            break;
        text++;
    }
    /* (clang's one modifier of two letters: %cc, as %c) */
    if (text[0] == 'c' && text[1] == 'c')
        text++;
    if ((*text >= 'a' && *text <= 'z') || (*text >= 'A' && *text <= 'Z'))
        text++;
    if (*text == '[') {
        reference.name = ++text;
        reference.length = strcspn(text, "]");
        text += reference.length;
        if (!*text)
            reference.fault = AssemblyFault::Unterminated;
        else if (text++; !reference.length)
            reference.fault = AssemblyFault::Empty;
        return true;
    }
    if (*text < '0' || *text > '9') {
        reference.fault = AssemblyFault::Escape;
        return true;
    }
    for (; *text >= '0' && *text <= '9'; text++)
        if (reference.number < 100000)
            reference.number =
                reference.number * 10 + static_cast<uint32_t>(*text - '0');
    return true;
}

/* the legacy register one of x86-64's eight is (0 a, 1 b, 2 c, 3 d, 4 si,
   5 di, 6 bp, 7 sp) under any of its names, else -1 */
inline int assembly_legacy_register(const char *name)
{
    static constexpr std::array<const char *, 8> words = {
        "ax", "bx", "cx", "dx", "si", "di", "bp", "sp"};
    size_t length = strlen(name);
    if (length == 3 && (*name == 'r' || *name == 'e'))
        name++;
    else if (length != 2)
        return -1;
    for (size_t i = 0; i < words.size(); i++) {
        if (!strcmp(name, words[i]))
            return static_cast<int>(i);
        if (length == 2 && i < 4 && name[0] == words[i][0] &&
            (name[1] == 'l' || name[1] == 'h'))
            return static_cast<int>(i);
    }
    return -1;
}

/* whether a clobber's name and an operand's register are one to clang, which
   takes x0 and w0 for two */
inline bool assembly_same_register(bool x64, const char *clobber,
                                   const char *reg)
{
    if (!strcmp(clobber, reg))
        return true;
    return x64 && assembly_legacy_register(clobber) >= 0 &&
           assembly_legacy_register(clobber) == assembly_legacy_register(reg);
}

/* x86-64: the register a constraint letter names, null none */
inline const char *assembly_letter_register(bool x64, const char *constraint)
{
    struct Letter {
        char letter;
        const char *name;
    };
    static constexpr auto fixed =
        std::to_array<Letter>({{.letter = 'a', .name = "ax"},
                               {.letter = 'b', .name = "bx"},
                               {.letter = 'c', .name = "cx"},
                               {.letter = 'd', .name = "dx"},
                               {.letter = 'S', .name = "si"},
                               {.letter = 'D', .name = "di"}});
    constraint += strspn(constraint, "=+&%");
    if (!x64 || !*constraint || constraint[1])
        return nullptr;
    for (const auto &f : fixed)
        if (f.letter == *constraint)
            return f.name;
    return nullptr;
}

/* a register's name and what it says in a declaration at namespace scope:
   the bits it holds, 0 where no such variable may be ([impl.clang]:
   validateGlobalRegisterVariable, no register reserved) */
inline uint32_t assembly_global_register_bits(bool x64, const char *name)
{
    if (!x64) {
        /* (x18: clang wants -ffixed-x18 or a platform that reserves it; vcc
           never gives it to anything) */
        if (!strcmp(name, "sp") || !strcmp(name, "x0") || !strcmp(name, "x18"))
            return 64;
        if (!strcmp(name, "w0") || !strcmp(name, "w18"))
            return 32;
        return 0;
    }
    if (!strcmp(name, "rsp") || !strcmp(name, "rbp"))
        return 64;
    if (!strcmp(name, "esp") || !strcmp(name, "ebp"))
        return 32;
    return 0;
}

/* a register's name without the "%" or "#" that may precede it */
inline const char *assembly_register_name(const char *name)
{
    if (*name == '%' || *name == '#')
        name++;
    return name;
}

/* a run of the registers GCC numbers: `count` of them from `prefix` `first` */
struct AssemblyNumberedRun {
    const char *prefix;
    uint8_t first, count;
};

/* the register `number` names, as a clobber or an asm label does, written to
   `name` (what clang's getGCCRegNames has at that index); false: none */
inline bool assembly_numbered_register(bool x64, const char *number,
                                       std::array<char, 8> &name)
{
    static constexpr auto x86_64_runs = std::to_array<AssemblyNumberedRun>(
        {{.prefix = "xmm", .first = 0, .count = 8},
         {.prefix = "mm", .first = 0, .count = 8},
         {.prefix = "r", .first = 8, .count = 8},
         {.prefix = "xmm", .first = 8, .count = 8},
         {.prefix = "ymm", .first = 0, .count = 16},
         {.prefix = "xmm", .first = 16, .count = 16},
         {.prefix = "ymm", .first = 16, .count = 16},
         {.prefix = "zmm", .first = 0, .count = 32},
         {.prefix = "k", .first = 0, .count = 8},
         {.prefix = "cr", .first = 0, .count = 1},
         {.prefix = "cr", .first = 2, .count = 3},
         {.prefix = "cr", .first = 8, .count = 1},
         {.prefix = "dr", .first = 0, .count = 4},
         {.prefix = "dr", .first = 6, .count = 2},
         {.prefix = "bnd", .first = 0, .count = 4},
         {.prefix = "tmm", .first = 0, .count = 8},
         {.prefix = "r", .first = 16, .count = 16}});
    static constexpr auto arm64_runs = std::to_array<AssemblyNumberedRun>(
        {{.prefix = "w", .first = 0, .count = 31},
         {.prefix = "wsp", .first = 0, .count = 0},
         {.prefix = "x", .first = 0, .count = 29},
         {.prefix = "fp", .first = 0, .count = 0},
         {.prefix = "lr", .first = 0, .count = 0},
         {.prefix = "sp", .first = 0, .count = 0},
         {.prefix = "s", .first = 0, .count = 32},
         {.prefix = "d", .first = 0, .count = 32},
         {.prefix = "v", .first = 0, .count = 32},
         {.prefix = "z", .first = 0, .count = 32},
         {.prefix = "p", .first = 0, .count = 16},
         {.prefix = "pn", .first = 0, .count = 8}});
    static constexpr std::array<const char *, 22> legacy = {
        "ax",   "dx",    "cx",    "bx",    "si",      "di",    "bp",    "sp",
        "st",   "st(1)", "st(2)", "st(3)", "st(4)",   "st(5)", "st(6)", "st(7)",
        "argp", "flags", "fpcr",  "fpsr",  "dirflag", "frame"};
    uint32_t index = 0;
    if (!*number || strlen(number) > 4)
        return false;
    for (const char *digit = number; *digit; digit++) {
        if (*digit < '0' || *digit > '9')
            return false;
        index = index * 10 + static_cast<uint32_t>(*digit - '0');
    }
    name = {};
    const AssemblyNumberedRun *run = arm64_runs.data();
    size_t runs = arm64_runs.size();
    if (x64) {
        if (index < legacy.size()) {
            memcpy(name.data(), legacy[index], strlen(legacy[index]));
            return true;
        }
        index -= static_cast<uint32_t>(legacy.size());
        run = x86_64_runs.data();
        runs = x86_64_runs.size();
    }
    for (; runs; run++, runs--) {
        const size_t length = strlen(run->prefix);
        uint32_t count = run->count;
        if (!count)
            count = 1; /* (a register whose name has no number) */
        if (index >= count) {
            index -= count;
            continue;
        }
        memcpy(name.data(), run->prefix, length);
        if (!run->count)
            return true;
        uint32_t n = run->first + index;
        size_t at = length;
        if (n >= 10)
            name[at++] = static_cast<char>('0' + n / 10);
        name[at] = static_cast<char>('0' + n % 10);
        return true;
    }
    return false;
}

/* whether s is prefix then a decimal number in [0, limit] */
inline bool assembly_name_is_numbered(const char *s, const char *prefix,
                                      int limit)
{
    size_t n = strlen(prefix);

    if (strncmp(s, prefix, n) != 0 || !s[n])
        return false;
    if (s[n] == '0' && s[n + 1])
        return false;
    int v = 0;
    for (const char *p = s + n; *p; p++) {
        if (*p < '0' || *p > '9' || v > limit)
            return false;
        v = v * 10 + (*p - '0');
    }
    return v <= limit;
}

/* whether the target has a register of this name (a register variable's, a
   clobber's): clang's isValidGCCRegisterName, and a few it lacks (arm64's
   q0, x86-64's cr1) */
inline bool assembly_register_is_known(bool x64, const char *s)
{
    struct Numbered {
        const char *prefix;
        int limit;
    };
    s = assembly_register_name(s);
    if (!*s)
        return false;
    std::array<char, 8> numbered_name = {0};
    if (assembly_numbered_register(x64, s, numbered_name))
        return true;
    if (!x64) {
        static constexpr auto names =
            std::to_array<const char *>({"sp", "wsp", "fp", "lr", "za", "zt0"});
        static constexpr auto numbered =
            std::to_array<Numbered>({{.prefix = "x", .limit = 31},
                                     {.prefix = "w", .limit = 31},
                                     {.prefix = "r", .limit = 30},
                                     {.prefix = "v", .limit = 31},
                                     {.prefix = "d", .limit = 31},
                                     {.prefix = "s", .limit = 31},
                                     {.prefix = "q", .limit = 31},
                                     {.prefix = "h", .limit = 31},
                                     {.prefix = "b", .limit = 31},
                                     {.prefix = "z", .limit = 31},
                                     {.prefix = "pn", .limit = 15},
                                     {.prefix = "p", .limit = 15}});

        for (const char *n : names)
            if (!strcmp(s, n))
                return true;
        bool found = false;
        for (const auto &r : numbered)
            found = found || assembly_name_is_numbered(s, r.prefix, r.limit);
        return found;
    }
    static constexpr auto names = std::to_array<const char *>(
        {"ax",  "bx",   "cx",    "dx",   "si",   "di",      "bp",   "sp",
         "eax", "ebx",  "ecx",   "edx",  "esi",  "edi",     "ebp",  "esp",
         "rax", "rbx",  "rcx",   "rdx",  "rsi",  "rdi",     "rbp",  "rsp",
         "al",  "bl",   "cl",    "dl",   "ah",   "bh",      "ch",   "dh",
         "st",  "argp", "flags", "fpsr", "fpcr", "dirflag", "frame"});
    static constexpr auto numbered =
        std::to_array<Numbered>({{.prefix = "xmm", .limit = 31},
                                 {.prefix = "ymm", .limit = 31},
                                 {.prefix = "zmm", .limit = 31},
                                 {.prefix = "mm", .limit = 7},
                                 {.prefix = "k", .limit = 7},
                                 {.prefix = "cr", .limit = 8},
                                 {.prefix = "dr", .limit = 7},
                                 {.prefix = "tmm", .limit = 7},
                                 {.prefix = "bnd", .limit = 3}});

    for (const char *n : names)
        if (!strcmp(s, n))
            return true;
    for (const auto &r : numbered)
        if (assembly_name_is_numbered(s, r.prefix, r.limit))
            return true;
    if (!strncmp(s, "st(", 3) && s[3] >= '0' && s[3] <= '7' && s[4] == ')' &&
        !s[5])
        return true;
    /* r8-r31, and their d, w and b parts */
    if (s[0] != 'r')
        return false;
    std::array<char, 8> part = {0};
    size_t n = strlen(s);
    if (n > 2 && n < sizeof part &&
        (s[n - 1] == 'd' || s[n - 1] == 'w' || s[n - 1] == 'b')) {
        memcpy(part.data(), s, n - 1);
        s = part.data();
    }
    return assembly_name_is_numbered(s, "r", 31) && strcmp(s, "r0") != 0 &&
           !(s[1] >= '0' && s[1] <= '7' && !s[2]);
}

/* the register `spelled` names, as the target spells it: a number is an
   index in GCC's list, and a "%" may precede a name */
inline const char *assembly_register_spelling(bool x64, const char *spelled,
                                              std::array<char, 8> &numbered)
{
    const char *name = assembly_register_name(spelled);
    if (assembly_numbered_register(x64, name, numbered))
        return numbered.data();
    /* arm64's other names of x0 to x30, as clang has them: r0 to r30 */
    if (!x64 && assembly_name_is_numbered(name, "r", 30)) {
        snprintf(numbered.data(), numbered.size(), "x%s", name + 1);
        return numbered.data();
    }
    return name;
}

/* whether the outputs' constraint has a register's letter, for the tie */
inline bool assembly_output_in_register(const char *constraint)
{
    return strpbrk(constraint, "abcdSDAqQRrgxyvwtufkUY") != nullptr;
}

} // namespace frontend

#endif
