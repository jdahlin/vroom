/* vcc emitter: -S text for Mach-O (Apple's assembler dialect)
 *
 * The emitter prints one GNU/ELF dialect; the object backend writes Mach-O
 * itself from the items, so only the text output needs this pass.  It is a
 * line rewrite of what the emitter prints (and of top-level asm, which on
 * Darwin is already in this dialect and passes unchanged):
 *   .type/.size/.protected/.note.GNU-stack   dropped
 *   ELF sections                             their __SEG,__sect
 *   .hidden / .weak                          .private_extern / .weak_definition
 *                                            (defined here) or .weak_reference
 *   .xword .word .hword .zero                .quad .long .short .space
 *   :lo12:x+k  :got:x  :got_lo12:x  adrp x   x@PAGEOFF+k  x@GOTPAGE  ...
 *   .Lname                                   Lname (Mach-O's assembler-local)
 */
module;

#include <array>
#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

static bool a64_darwin_is_identifier_character(char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '_' || ch == '.' || ch == '$';
}

static bool a64_darwin_text_starts_with(const char *p, const char *e,
                                        const char *w)
{
    size_t n = strlen(w);

    return static_cast<size_t>(e - p) >= n && !memcmp(p, w, n);
}

/* a label "name:" at the start of some line of the text */
static bool a64_darwin_label_is_defined(const char *t, size_t tn, const char *s,
                                        size_t n)
{
    for (const char *p = t, *e = t + tn; p < e;) {
        const char *nl = static_cast<const char *>(
            memchr(p, '\n', static_cast<size_t>(e - p)));
        const char *le = nullptr;
        if (nl) {
            le = nl;
        } else {
            le = e;
        }

        if (static_cast<size_t>(le - p) == n + 1 && !memcmp(p, s, n) &&
            p[n] == ':')
            return true;
        p = le + 1;
    }
    return false;
}

/* a symbol expression x, x+k or x-k with a relocation specifier: x@SPEC+k */
static const char *a64_darwin_relocation_translate(common::Buffer *o,
                                                   const char *p, const char *e,
                                                   const char *spec)
{
    const char *s = p, *k = nullptr;

    while (p < e && *p != ']' && *p != ',' && *p != '\n' && *p != ' ')
        p++;
    for (k = s + 1; k < p && *k != '+' && *k != '-'; k++)
        ;
    if (s + 1 < p && s[0] == '.' && s[1] == 'L')
        s++;
    common::vtext_append(o, s, static_cast<size_t>(k - s));
    common::vtext_string_append(o, spec);
    common::vtext_append(o, k, static_cast<size_t>(p - k));
    return p;
}

/* a .xword/.word of a symbol before the next section directive */
static bool a64_darwin_data_has_relocations(const char *p, const char *end)
{
    while (p < end) {
        const char *nl = static_cast<const char *>(
            memchr(p, '\n', static_cast<size_t>(end - p)));
        const char *le = nullptr;
        if (nl) {
            le = nl;
        } else {
            le = end;
        }

        if (a64_darwin_text_starts_with(p, le, "\t.section") ||
            a64_darwin_text_starts_with(p, le, "\t.data") ||
            a64_darwin_text_starts_with(p, le, "\t.text") ||
            a64_darwin_text_starts_with(p, le, "\t.bss"))
            return false;
        if ((a64_darwin_text_starts_with(p, le, "\t.xword\t") &&
             !(p[8] >= '0' && p[8] <= '9') && p[8] != '-') ||
            (a64_darwin_text_starts_with(p, le, "\t.word\t") &&
             !(p[7] >= '0' && p[7] <= '9') && p[7] != '-'))
            return true;
        p = le + 1;
    }
    return false;
}

static void a64_darwin_section_translate(common::Buffer *o, const char *p,
                                         const char *e, const char *end)
{
    /* p: after "\t.section\t" */
    if (a64_darwin_text_starts_with(p, e, ".rodata.str1.")) {
        common::vtext_string_append(
            o, "\t.section\t__TEXT,__cstring,cstring_literals\n");
    } else if (a64_darwin_text_starts_with(p, e, ".rodata") ||
               a64_darwin_text_starts_with(p, e, "\".rodata")) {
        /* const data holding addresses is __DATA,__const (no text relocations), as clang */
        common::vtext_string_append(o,
                                    a64_darwin_data_has_relocations(e + 1, end)
                                        ? "\t.section\t__DATA,__const\n"
                                        : "\t.section\t__TEXT,__const\n");
    } else if (a64_darwin_text_starts_with(p, e, ".tdata")) {
        common::vtext_string_append(
            o, "\t.section\t__DATA,__thread_data,thread_local_regular\n");
    } else if (a64_darwin_text_starts_with(p, e, ".tbss")) {
        common::vtext_string_append(
            o, "\t.section\t__DATA,__thread_bss,thread_local_zerofill\n");
    } else if (a64_darwin_text_starts_with(p, e, ".tlv")) {
        common::vtext_string_append(
            o, "\t.section\t__DATA,__thread_vars,thread_local_variables\n");
    } else if (a64_darwin_text_starts_with(p, e, ".init_array")) {
        common::vtext_string_append(
            o, "\t.section\t__DATA,__mod_init_func,mod_init_funcs\n");
    } else if (a64_darwin_text_starts_with(p, e, ".debug_")) {
        const char *q = static_cast<const char *>(
            memchr(p, ',', static_cast<size_t>(e - p)));
        if (!q)
            q = e;
        common::vtext_string_append(o, "\t.section\t__DWARF,__");
        common::vtext_append(
            o, p + 1, std::min(static_cast<size_t>(q - p - 1), size_t{14}));
        common::vtext_string_append(o, ",regular,debug\n");
    } else if (a64_darwin_text_starts_with(p, e, ".fini_array")) {
        common::vtext_string_append(
            o, "\t.section\t__DATA,__mod_term_func,mod_term_funcs\n");
    } else if (*p == '"') {
        /* section("seg,sect") as the attribute gave it */
        const char *q = static_cast<const char *>(
            memchr(p + 1, '"', static_cast<size_t>(e - p - 1)));

        common::vtext_string_append(o, "\t.section\t");
        size_t selected = 0;
        if (q) {
            selected = static_cast<size_t>(q - p - 1);
        } else {
            selected = 0;
        }
        common::vtext_append(o, p + 1, selected);
        common::vtext_char_append(o, '\n');
    } else {
        common::vtext_string_append(o, "\t.section\t");
        common::vtext_append(o, p, static_cast<size_t>(e - p));
        common::vtext_char_append(o, '\n');
    }
}

void a64_darwin_text_translate(common::Buffer *o, const char *t, size_t tn)
{
    struct Dir {
        const char *from, *to;
    };
    static const auto dirs = std::to_array<Dir>({
        {.from = "\t.xword\t", .to = "\t.quad\t"},
        {.from = "\t.word\t", .to = "\t.long\t"},
        {.from = "\t.hword\t", .to = "\t.short\t"},
        {.from = "\t.zero\t", .to = "\t.space\t"},
        {.from = "\t.hidden\t", .to = "\t.private_extern\t"},
    });

    for (const char *p = t, *e = t + tn; p < e;) {
        const char *nl = static_cast<const char *>(
            memchr(p, '\n', static_cast<size_t>(e - p)));
        const char *le = nullptr;
        if (nl) {
            le = nl;
        } else {
            le = e;
        }

        if (a64_darwin_text_starts_with(p, le, "\t.type\t") ||
            a64_darwin_text_starts_with(p, le, "\t.size\t") ||
            a64_darwin_text_starts_with(p, le, "\t.protected\t") ||
            a64_darwin_text_starts_with(p, le,
                                        "\t.section\t\".note.GNU-stack\""))
            goto next;
        if (a64_darwin_text_starts_with(p, le, "\t.section\t")) {
            a64_darwin_section_translate(o, p + 10, le, e);
            goto next;
        }
        if (a64_darwin_text_starts_with(p, le, "\t.bss")) {
            common::vtext_string_append(o, "\t.section\t__DATA,__bss\n");
            goto next;
        }
        if (a64_darwin_text_starts_with(p, le, "\t.weak\t")) {
            /* ELF's .weak makes the symbol global too; Mach-O's
               .weak_definition does not, and a local weak definition is
               not merged with the other translation units' copies */
            bool defined = a64_darwin_label_is_defined(
                t, tn, p + 7, static_cast<size_t>(le - p - 7));
            if (defined) {
                common::vtext_string_append(o, "\t.globl\t");
                common::vtext_append(o, p + 7, static_cast<size_t>(le - p - 7));
                common::vtext_char_append(o, '\n');
            }
            common::vtext_string_append(o, defined ? "\t.weak_definition\t"
                                                   : "\t.weak_reference\t");
            common::vtext_append(o, p + 7, static_cast<size_t>(le - p - 7));
            common::vtext_char_append(o, '\n');
            goto next;
        }
        for (auto dir : dirs)
            if (a64_darwin_text_starts_with(p, le, dir.from)) {
                common::vtext_string_append(o, dir.to);
                p += strlen(dir.from);
                break;
            }
        {
            bool adrp = a64_darwin_text_starts_with(p, le, "\tadrp\t");
            bool ins = p < le && p[0] == '\t' && p + 1 < le && p[1] != '.';

            for (const char *q = p; q < le;) {
                if (ins && *q == ':' &&
                    a64_darwin_text_starts_with(q, le, ":lo12:")) {
                    q = a64_darwin_relocation_translate(o, q + 6, le,
                                                        "@PAGEOFF");
                } else if (ins && a64_darwin_text_starts_with(
                                      q, le, ":vcc_tlvp_lo12:")) {
                    q = a64_darwin_relocation_translate(o, q + 15, le,
                                                        "@TLVPPAGEOFF");
                } else if (ins &&
                           a64_darwin_text_starts_with(q, le, ":vcc_tlvp:")) {
                    q = a64_darwin_relocation_translate(o, q + 10, le,
                                                        "@TLVPPAGE");
                } else if (ins &&
                           a64_darwin_text_starts_with(q, le, ":got_lo12:")) {
                    q = a64_darwin_relocation_translate(o, q + 10, le,
                                                        "@GOTPAGEOFF");
                } else if (ins && a64_darwin_text_starts_with(q, le, ":got:")) {
                    q = a64_darwin_relocation_translate(o, q + 5, le,
                                                        "@GOTPAGE");
                } else if (adrp && *q == ',' && q + 2 < le && q[2] != ':') {
                    common::vtext_string_append(o, ", ");
                    q += 2;
                    q = a64_darwin_relocation_translate(o, q, le, "@PAGE");
                } else if (*q == '.' && q + 1 < le && q[1] == 'L' &&
                           (q == p ||
                            !a64_darwin_is_identifier_character(q[-1]))) {
                    q++; /* .Lx: Mach-O's local labels are Lx */
                } else {
                    common::vtext_char_append(o, *q++);
                }
            }
            common::vtext_char_append(o, '\n');
        }
    next:
        p = le + 1;
    }
}
/* [ext:gnu_attributes] a unit's constructors and destructors: Mach-O's
   __mod_init_func has no priorities, so its entries are sorted here, a smaller
   priority first and those without one last.  A destructor is registered at the
   start by __cxa_atexit, as clang does: a program's exit runs them from the
   last to the first */
void a64_darwin_start_table_append(cc::Unit *c, common::Buffer *b,
                                   const CodegenUnit &unit)
{
    struct Entry {
        uint32_t priority;
        bool registers; /* a destructor */
        uint32_t function;
    };
    constexpr uint32_t no_priority = 65535;
    common::vector<Entry> entries;
    for (const CodegenChunk &chunk : unit.chunks_range()) {
        auto function = static_cast<uint32_t>(chunk.key >> 1);
        if ((chunk.key & 1) || chunk.key >= uint64_t{1} << 62 ||
            function >= codegen_symbol_count(c))
            continue;
        const cc::Attrs *a = codegen_symbol_attributes(c, function);
        uint32_t priority = no_priority;
        if (a->prio)
            priority = a->prio;
        for (bool registers : {false, true})
            if ((!registers && a->constructor) || (registers && a->destructor))
                entries.push_back({.priority = priority,
                                   .registers = registers,
                                   .function = function});
    }
    std::sort(entries.begin(), entries.end(),
              [](const Entry &x, const Entry &y) {
                  if (x.priority != y.priority)
                      return x.priority < y.priority;
                  if (x.registers != y.registers)
                      return y.registers;
                  return x.function < y.function;
              });
    for (const Entry &entry : entries) {
        if (!entry.registers)
            continue;
        common::buffer_format_append(
            b, "\t.text\n\t.p2align\t2\n___vcc_register_%u:\n", entry.function);
        common::vtext_string_append(b, "\tadrp\tx0, ");
        codegen_symbol_name_append(c, b, entry.function);
        common::vtext_string_append(b, "\n\tadd\tx0, x0, :lo12:");
        codegen_symbol_name_append(c, b, entry.function);
        common::vtext_string_append(b, "\n\tmov\tx1, #0\n"
                                       "\tadrp\tx2, ___dso_handle\n"
                                       "\tadd\tx2, x2, :lo12:___dso_handle\n"
                                       "\tb\t___cxa_atexit\n");
    }
    if (!entries.empty())
        common::vtext_string_append(
            b, "\t.section\t.init_array,\"aw\",@init_array\n\t.p2align\t3\n");
    for (const Entry &entry : entries) {
        common::vtext_string_append(b, "\t.xword\t");
        if (entry.registers)
            common::buffer_format_append(b, "___vcc_register_%u",
                                         entry.function);
        else
            codegen_symbol_name_append(c, b, entry.function);
        common::vtext_char_append(b, '\n');
    }
    entries.release();
}
} // namespace codegen

} // extern "C++"
