/* apple-dialect-translate.c: Apple's assembler dialect to the GNU/ELF one the assembler parses, text
 * to text (macho_dialect_translate, declared in as/as.h): the inverse of the code generator's Darwin
 * text output (sections, x@PAGE/@PAGEOFF operands, Lname, .private_extern, ';' comments), dropping
 * directives that have no meaning for the Mach-O writer.
 *
 * It uses nothing of the assembler's state and keeps none, so any thread may call it.  It reads a
 * range and returns a malloc'ed copy that the caller frees (padded with zero bytes after the end, as
 * the assembler's SIMD scanning needs).  Callers: driver/job.cpp (-c and assembler jobs for Darwin) and
 * bin/vasm. */
module;

#include <ctype.h>
#include <array>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

module as;

import :internal;

extern "C++" {

namespace as
{

static bool dt_id(char c)
{
    return isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' ||
           c == '$';
}

static bool dt_word(const char *p, const char *e, const char *w)
{
    size_t n = strlen(w);

    return static_cast<size_t>(e - p) >= n && !memcmp(p, w, n) &&
           (p + n == e || !dt_id(p[n]));
}

/* __SEG,__sect -> the ELF section the Mach-O writer maps back to it */
static void dt_section(common::Buffer *b, const char *p, const char *e)
{
    static const struct {
        const char *m, *elf;
    } t[] = {
        {.m = "__TEXT,__text", .elf = "\t.text\n"},
        {.m = "__TEXT,__cstring",
         .elf = "\t.section\t.rodata.str1.1,\"aMS\",@progbits,1\n"},
        {.m = "__TEXT,__const", .elf = "\t.section\t.rodata,\"a\",@progbits\n"},
        {.m = "__DATA,__const", .elf = "\t.section\t.rodata,\"a\",@progbits\n"},
        {.m = "__DATA,__data", .elf = "\t.data\n"},
        {.m = "__DATA,__bss", .elf = "\t.bss\n"},
        {.m = "__DATA,__mod_init_func",
         .elf = "\t.section\t.init_array,\"aw\",@init_array\n"},
        {.m = "__DATA,__mod_term_func",
         .elf = "\t.section\t.fini_array,\"aw\",@fini_array\n"},
        {.m = "__DATA,__thread_vars",
         .elf = "\t.section\t.tlv,\"aw\",@progbits\n"},
        {.m = "__DATA,__thread_data",
         .elf = "\t.section\t.tdata,\"awT\",@progbits\n"},
        {.m = "__DATA,__thread_bss",
         .elf = "\t.section\t.tbss,\"awT\",@nobits\n"},
    };
    const char *q = p;
    int commas = 0;

    while (q < e && !(*q == ',' && ++commas == 2) && *q != ' ' && *q != '\t')
        q++;
    for (auto entry : t)
        if (static_cast<size_t>(q - p) == strlen(entry.m) &&
            !memcmp(p, entry.m, static_cast<size_t>(q - p))) {
            common::buffer_string_append(b, entry.elf);
            return;
        }
    if (static_cast<size_t>(q - p) > 10 && !memcmp(p, "__DWARF,__", 10)) {
        /* __DWARF,__debug_NAME -> .debug_NAME */
        common::buffer_string_append(b, "\t.section\t.");
        common::buffer_append(b, p + 10, static_cast<size_t>(q - p - 10));
        common::buffer_string_append(b, ",\"\",@progbits\n");
        return;
    }
    /* section("seg,sect") as the attribute gave it; flags from the segment and type
	 * (the Mach-O writer gives each such name its own section) */
    {
        const char *te = q;
        bool text = q - p > 7 && !memcmp(p, "__TEXT,", 7);

        while (te < e && *te != '\n')
            te++;
        bool code = memmem(q, static_cast<size_t>(te - q), "pure_instructions",
                           17) != nullptr;
        bool zero =
            memmem(q, static_cast<size_t>(te - q), "zerofill", 8) != nullptr;

        /* the whole spec (seg,sect[,type[,attrs]]): the writer makes it its own section */
        const char *se = te;
        while (se > p && (se[-1] == ' ' || se[-1] == '\t' || se[-1] == '\r'))
            se--;
        common::buffer_string_append(b, "\t.section\t\"");
        common::buffer_append(b, p, static_cast<size_t>(se - p));
        const char *selected = nullptr;
        if (code) {
            selected = "\",\"ax\",@progbits\n";
        } else if (zero) {
            selected = "\",\"aw\",@nobits\n";
        } else if (text) {
            selected = "\",\"a\",@progbits\n";
        } else {
            selected = "\",\"aw\",@progbits\n";
        }
        common::buffer_string_append(b, selected);
    }
}

/* one operand line: Lname -> .Lname, x@SPEC+k -> :mod:x+k */
static void dt_operands(common::Buffer *b, const char *p, const char *e)
{
    static const struct {
        const char *spec, *mod;
    } sp[] = {
        {.spec = "GOTPAGEOFF", .mod = ":got_lo12:"},
        {.spec = "GOTPAGE", .mod = ":got:"},
        {.spec = "TLVPPAGEOFF", .mod = ":vcc_tlvp_lo12:"},
        {.spec = "TLVPPAGE", .mod = ":vcc_tlvp:"},
        {.spec = "PAGEOFF", .mod = ":lo12:"},
        {.spec = "PAGE", .mod = ""},
    };
    bool quote = false;

    const char *p0 = p;

    while (p < e) {
        if (*p == '"') {
            quote = !quote;
            common::buffer_append(b, p++, 1);
            continue;
        }
        if (quote || !dt_id(*p) || *p == '.' ||
            isdigit(static_cast<unsigned char>(*p))) {
            if (*p == '\\' && quote && p + 1 < e)
                common::buffer_append(b, p++, 1);
            common::buffer_append(b, p++, 1);
            continue;
        }
        const char *s = p;

        while (p < e && dt_id(*p))
            p++;
        const char *mod = nullptr;
        const char *after = p;

        if (p < e && *p == '@')
            for (auto entry : sp)
                if (dt_word(p + 1, e, entry.spec)) {
                    mod = entry.mod;
                    after = p + 1 + strlen(entry.spec);
                    break;
                }
        if (mod)
            common::buffer_string_append(b, mod);
        if (s[0] == 'L' && !(static_cast<size_t>(p - s) == 2 && s[1] == 'R') &&
            !(s > p0 && s[-1] == '.'))
            common::buffer_string_append(
                b, "."); /* Mach-O's assembler-local Lname is ELF's .Lname */
        common::buffer_append(b, s, static_cast<size_t>(p - s));
        p = after;
    }
}

/* split "a, b, c" (to c) into up to 8 trimmed fields */
static int dt_fields(const char *a, const char *c, const char **f,
                     const char **fe)
{
    int n = 0;

    while (a < c && n < 8) {
        while (a < c && (*a == ' ' || *a == '\t'))
            a++;
        const char *q = a;

        while (q < c && *q != ',')
            q++;
        const char *r = q;

        while (r > a && (r[-1] == ' ' || r[-1] == '\t'))
            r--;
        f[n] = a, fe[n] = r, n++;
        if (q < c) {
            a = q + 1;
        } else {
            a = c;
        }
    }
    return n;
}

static long dt_num(const char *a, const char *e)
{
    long v = 0;

    for (; a < e && *a >= '0' && *a <= '9'; a++)
        v = v * 10 + (*a - '0');
    return v;
}

/* sym size in sec, aligned 1 << al: as a .pushsection block */
static void dt_zero(common::Buffer *b, const char *sec, const char *y,
                    const char *ye, long size, long al)
{
    std::array<char, 96> t;

    common::buffer_string_append(b, "\t.pushsection\t");
    common::buffer_string_append(b, sec);
    snprintf(t.data(), sizeof t, "\n\t.p2align\t%ld\n", al);
    common::buffer_string_append(b, t.data());
    if (y) {
        dt_operands(b, y, ye);
        common::buffer_string_append(b, ":");
    }
    long selected = 0;
    if (size) {
        selected = size;
    } else {
        selected = 1;
    }
    snprintf(t.data(), sizeof t, "\n\t.zero\t%ld\n\t.popsection", selected);
    common::buffer_string_append(b, t.data());
}

/* Apple's NEON spelling "op.T vA, vB" -> "op vA.T, vB.T" (and vA[i] -> vA.T[i]) */
static bool dt_neon(common::Buffer *b, const char *s, const char *c)
{
    const char *m = s, *d = nullptr;

    while (m < c && *m != ' ' && *m != '\t')
        m++;
    if (!isalpha(static_cast<unsigned char>(*s)) ||
        memchr(s, ':', static_cast<size_t>(m - s)))
        return false; /* a label */
    d = static_cast<const char *>(memchr(s, '.', static_cast<size_t>(m - s)));
    if (!d) {
        /* "mov d0, v1[1]": the lane size from the scalar register */
        static const auto lane =
            std::to_array<const char *const>({".b", ".h", ".s", ".d"});
        const char *r = m, *lb = nullptr;

        while (r < c && (*r == ' ' || *r == '\t'))
            r++;
        lb = static_cast<const char *>(
            memchr(r, '[', static_cast<size_t>(c - r)));
        if (!lb || r + 1 >= c || !strchr("bhsd", *r) ||
            !isdigit(static_cast<unsigned char>(r[1])) ||
            memchr(r, '.', static_cast<size_t>(c - r)))
            return false;
        const char *v = lb;

        while (v > r && isdigit(static_cast<unsigned char>(v[-1])))
            v--;
        if (v == lb || v == r || (v[-1] != 'v' && v[-1] != 'V'))
            return false;
        common::Buffer t = {.p = nullptr};

        common::buffer_append(&t, "\t", 1);
        common::buffer_append(&t, s, static_cast<size_t>(lb - s));
        common::buffer_string_append(
            &t, lane[static_cast<size_t>(strchr("bhsd", *r) - "bhsd")]);
        common::buffer_append(&t, lb, static_cast<size_t>(c - lb));
        dt_operands(b, t.p, t.p + t.n);
        free(t.p);
        return true;
    }
    if (d == s || (d - s == 1 && *s == 'b') || d + 1 >= m ||
        (!(d[1] >= '0' && d[1] <= '9') &&
         !(m - d == 2 && strchr("bhsdq", d[1]))))
        return false;
    common::Buffer t = {.p = nullptr};
    /* operands after the first: widening and narrowing ops name the destination's arrangement */
    static const struct {
        const char *op, *t, *src;
    } wide[] = {
        {.op = "sshll", .t = ".2d", .src = ".2s"},
        {.op = "sshll", .t = ".4s", .src = ".4h"},
        {.op = "sshll", .t = ".8h", .src = ".8b"},
        {.op = "ushll", .t = ".2d", .src = ".2s"},
        {.op = "ushll", .t = ".4s", .src = ".4h"},
        {.op = "ushll", .t = ".8h", .src = ".8b"},
        {.op = "sxtl", .t = ".2d", .src = ".2s"},
        {.op = "sxtl", .t = ".4s", .src = ".4h"},
        {.op = "sxtl", .t = ".8h", .src = ".8b"},
        {.op = "uxtl", .t = ".2d", .src = ".2s"},
        {.op = "uxtl", .t = ".4s", .src = ".4h"},
        {.op = "uxtl", .t = ".8h", .src = ".8b"},
        {.op = "sshll2", .t = ".2d", .src = ".4s"},
        {.op = "sshll2", .t = ".4s", .src = ".8h"},
        {.op = "sshll2", .t = ".8h", .src = ".16b"},
        {.op = "ushll2", .t = ".2d", .src = ".4s"},
        {.op = "ushll2", .t = ".4s", .src = ".8h"},
        {.op = "ushll2", .t = ".8h", .src = ".16b"},
        {.op = "sxtl2", .t = ".2d", .src = ".4s"},
        {.op = "sxtl2", .t = ".4s", .src = ".8h"},
        {.op = "sxtl2", .t = ".8h", .src = ".16b"},
        {.op = "uxtl2", .t = ".2d", .src = ".4s"},
        {.op = "uxtl2", .t = ".4s", .src = ".8h"},
        {.op = "uxtl2", .t = ".8h", .src = ".16b"},
        {.op = "uaddlp", .t = ".8h", .src = ".16b"},
        {.op = "uaddlp", .t = ".4s", .src = ".8h"},
        {.op = "uaddlp", .t = ".2d", .src = ".4s"},
        {.op = "uaddlp", .t = ".4h", .src = ".8b"},
        {.op = "uaddlp", .t = ".2s", .src = ".4h"},
        {.op = "uaddlp", .t = ".1d", .src = ".2s"},
        {.op = "saddlp", .t = ".8h", .src = ".16b"},
        {.op = "saddlp", .t = ".4s", .src = ".8h"},
        {.op = "saddlp", .t = ".2d", .src = ".4s"},
        {.op = "saddlp", .t = ".4h", .src = ".8b"},
        {.op = "saddlp", .t = ".2s", .src = ".4h"},
        {.op = "saddlp", .t = ".1d", .src = ".2s"},
        {.op = "uadalp", .t = ".8h", .src = ".16b"},
        {.op = "uadalp", .t = ".4s", .src = ".8h"},
        {.op = "uadalp", .t = ".2d", .src = ".4s"},
        {.op = "sadalp", .t = ".8h", .src = ".16b"},
        {.op = "sadalp", .t = ".4s", .src = ".8h"},
        {.op = "sadalp", .t = ".2d", .src = ".4s"},
        {.op = "xtn", .t = ".8b", .src = ".8h"},
        {.op = "xtn", .t = ".4h", .src = ".4s"},
        {.op = "xtn", .t = ".2s", .src = ".2d"},
        {.op = "xtn2", .t = ".16b", .src = ".8h"},
        {.op = "xtn2", .t = ".8h", .src = ".4s"},
        {.op = "xtn2", .t = ".4s", .src = ".2d"},
    };
    const char *src = nullptr;
    int nv = 0;

    for (const auto &entry : wide)
        if (strlen(entry.op) == static_cast<size_t>(d - s) &&
            !memcmp(entry.op, s, static_cast<size_t>(d - s)) &&
            strlen(entry.t) == static_cast<size_t>(m - d) &&
            !memcmp(entry.t, d, static_cast<size_t>(m - d)))
            src = entry.src;
    common::buffer_append(&t, "\t", 1);
    common::buffer_append(&t, s, static_cast<size_t>(d - s));
    for (const char *q = m; q < c; q++) {
        common::buffer_append(&t, q, 1);
        if ((*q == 'v' || *q == 'V') &&
            (q == m ||
             (!isalnum(static_cast<unsigned char>(q[-1])) && q[-1] != '_')) &&
            q + 1 < c && isdigit(static_cast<unsigned char>(q[1]))) {
            const char *r = q + 1;

            while (r < c && isdigit(static_cast<unsigned char>(r[0])))
                r++;
            if (r < c && (isalnum(static_cast<unsigned char>(*r)) ||
                          *r == '_' || *r == '.'))
                continue;
            common::buffer_append(&t, q + 1, static_cast<size_t>(r - q - 1));
            if (src && nv++)
                common::buffer_string_append(&t, src);
            else
                common::buffer_append(&t, d, static_cast<size_t>(m - d));
            q = r - 1;
        }
    }
    dt_operands(b, t.p, t.p + t.n);
    free(t.p);
    return true;
}

char *macho_dialect_translate(const char *t, size_t n, size_t *outn)
{
    common::Buffer b = {};
    static const auto drop = std::to_array<const char *const>({
        ".build_version",
        ".macosx_version_min",
        ".ios_version_min",
        ".loh",
        ".data_region",
        ".end_data_region",
        ".alt_entry",
    });
    /* (a section with a directive of its own) */
    struct OwnSection {
        const char *directive, *name;
    };
    static constexpr auto sections = std::to_array<OwnSection>({
        {.directive = ".const", .name = "__TEXT,__const"},
        {.directive = ".const_data", .name = "__DATA,__const"},
        {.directive = ".cstring", .name = "__TEXT,__cstring"},
        {.directive = ".literal4", .name = "__TEXT,__const"},
        {.directive = ".literal8", .name = "__TEXT,__const"},
        {.directive = ".literal16", .name = "__TEXT,__const"},
        {.directive = ".mod_init_func", .name = "__DATA,__mod_init_func"},
        {.directive = ".mod_term_func", .name = "__DATA,__mod_term_func"},
    });

    for (const char *p = t, *e = t + n; p < e;) {
        const char *nl = static_cast<const char *>(
            memchr(p, '\n', static_cast<size_t>(e - p)));
        const char *le = nullptr;
        if (nl) {
            le = nl;
        } else {
            le = e;
        }
        const char *c = p;
        bool quote = false;

        /* ';' starts a comment (outside strings) */
        for (; c < le; c++) {
            if (*c == '"' && (c == p || c[-1] != '\\'))
                quote = !quote;
            else if (*c == ';' && !quote)
                break;
        }
        const char *s = p;

        while (s < c && (*s == ' ' || *s == '\t'))
            s++;
        bool done = false, dropped = false;

        if (s < c && *s == '.') {
            for (size_t k = 0; k < std::size(drop) && !done; k++)
                if (dt_word(s, c, drop[k]))
                    done = dropped = true;
            for (const auto &entry : sections)
                if (!done && dt_word(s, c, entry.directive)) {
                    dt_section(&b, entry.name, entry.name + strlen(entry.name));
                    done = true;
                }
            if (!done && dt_word(s, c, ".section")) {
                const char *a = s + 8;

                while (a < c && (*a == ' ' || *a == '\t'))
                    a++;
                if (a + 1 < c && a[0] == '_' && a[1] == '_') {
                    dt_section(&b, a, c);
                    done = true;
                }
            }
            if (!done &&
                (dt_word(s, c, ".zerofill") || dt_word(s, c, ".tbss"))) {
                const char *f[8], *fe[8];
                bool tb = s[1] == 't';
                int k = dt_fields(s + (tb ? 5 : 9), c, f, fe);

                if (tb && k >= 2)
                    dt_zero(&b, ".tbss,\"awT\",@nobits", f[0], fe[0],
                            dt_num(f[1], fe[1]),
                            k > 2 ? dt_num(f[2], fe[2]) : 0);
                else if (!tb && k >= 4)
                    dt_zero(&b,
                            fe[1] - f[1] == 12 &&
                                    !memcmp(f[1], "__thread_bss", 12)
                                ? ".tbss,\"awT\",@nobits"
                                : ".bss",
                            f[2], fe[2], dt_num(f[3], fe[3]),
                            k > 4 ? dt_num(f[4], fe[4]) : 0);
                common::buffer_string_append(&b, "\n");
                done = true;
            }
            if (!done && dt_word(s, c, ".comm")) {
                const char *f[8], *fe[8];
                int k = dt_fields(s + 5, c, f, fe);
                std::array<char, 48> t2;

                common::buffer_string_append(&b, "\t.comm\t");
                dt_operands(&b, f[0], fe[0]);
                snprintf(t2.data(), sizeof t2, ", %ld, %ld\n",
                         k > 1 ? dt_num(f[1], fe[1]) : 0,
                         1L << (k > 2 ? dt_num(f[2], fe[2]) : 0));
                common::buffer_string_append(&b, t2.data());
                done = true;
            }
            if (!done && dt_word(s, c, ".private_extern")) {
                common::buffer_string_append(&b, "\t.hidden");
                dt_operands(&b, s + 15, c);
                common::buffer_string_append(&b, "\n");
                done = true;
            }
            if (!done && (dt_word(s, c, ".weak_definition") ||
                          dt_word(s, c, ".weak_reference"))) {
                common::buffer_string_append(&b, "\t.weak");
                dt_operands(&b, s + (s[6] == 'd' ? 16 : 15), c);
                common::buffer_string_append(&b, "\n");
                done = true;
            }
            if (dropped)
                common::buffer_string_append(
                    &b, "\n"); /* a dropped directive: keep the line count */
        }
        if (!done && s < c && *s != '.' && dt_neon(&b, s, c)) {
            common::buffer_string_append(&b, "\n");
            done = true;
        }
        if (!done) {
            dt_operands(&b, p, c);
            common::buffer_string_append(&b, "\n");
        }
        p = le + 1;
    }
    common::buffer_reserve(&b, 64);
    *outn = b.n;
    memset(b.p + b.n, 0, 64);
    return b.p;
}

} // namespace as

} // extern "C++"
