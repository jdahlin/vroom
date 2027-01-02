/*
 * Assembly contracts of C probes, x86-64 and arm64, compiled in process (no emulator, no assembler):
 *   switch-bitsets   src/test/vcc/switch_bitsets.c at -O0..3: a bounded switch
 *                    membership test is one unsigned guard and a single shift (at -O1 and up), and the negative
 *                    probes keep their branches
 *   constant-control src/test/vcc/constant_control.c: a constant condition drops the unreachable call, volatile and
 *                    atomic loads keep their memory read, a user-defined strcmp is not folded
 *   slot-observable  src/test/vcc/stack_cells.c: the volatile and atomic stack cells keep every access, even the
 *                    unread store (a mutant of the probe without it must be rejected by the contract)
 *   opt-rules-compile  the 26 probes of the former vcc-opt-rules.py compile at -O0..3 for both targets (the shape
 *                    checks of that script were off since the direct emitter went; the programs run in suite vcc)
 * The programs of these probes also run in `vtest vcc`.
 */
#include "check.h"
#include "collector.h"
#include "regex.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

/* the fixture: the checkout the sources are read from */
struct Contracts {
    char *root = nullptr;
};

Host suite_host;
FixtureRef<Contracts> workspace;

const char *workspace_up(FixtureFrame &, Contracts &c)
{
    c.root = text_dup(suite_host.source_root);
    return nullptr;
}

const std::array<const char *, 2> targets = {"x86_64-linux-gnu",
                                             "aarch64-linux-gnu"};

bool is_arm(const char *target)
{
    return !strncmp(target, "aarch64", 7);
}

/* the assembly of a probe, or null with *why */
char *assemble(const Contracts *c, const char *target, int level,
               const char *source, char **why)
{
    common::vector<char *> args;
    args.push_back(text_format("--target=%s", target));
    args.push_back(text_format("-O%d", level));
    args.push_back(text_dup("-ffreestanding"));
    args.push_back(text_dup("-fno-stack-protector"));
    args.push_back(text_dup("-S"));
    args.push_back(text_dup(source));
    args.push_back(text_dup("-o"));
    args.push_back(text_dup("-"));
    char *diagnostics = nullptr, *assembly = nullptr;
    if (compile_capture(c->root, args.data(), static_cast<int>(args.size()),
                        &diagnostics, &assembly)) {
        *why = text_format("does not compile:\n%.800s", diagnostics);
        return nullptr;
    }
    return assembly;
}

bool matches(const char *text, const char *pattern)
{
    const char *why = nullptr;
    Regex *r = regex_compile(pattern, &why);
    return r && regex_search(r, text, strlen(text));
}

/* a regular expression over text[0..length) */
bool found(const char *pattern, const char *text, size_t length, size_t from,
           Match *m)
{
    const char *why = nullptr;
    Regex *r = regex_compile(pattern, &why);
    return r && regex_find(r, text, length, from, m);
}

/* the start of the line `label:` in text, or -1 */
long label_position(const char *text, const char *label)
{
    char *needle = text_format("%s:", label);
    size_t n = strlen(needle);
    long at = -1;
    for (const char *line = text; *line;) {
        if (!strncmp(line, needle, n)) {
            at = line - text;
            break;
        }
        const char *next = strchr(line, '\n');
        if (!next)
            break;
        line = next + 1;
    }
    free(needle);
    return at;
}

/* ---- switch-bitsets ---- */

const std::array<const char *, 14> bitset_positive = {
    "bs32",          "bs64",          "bs_negative", "bs_min",
    "bs_umax",       "bs_u32",        "bs_ranges",   "bs_reverse",
    "bs_first",      "bs_no_default", "bs_selector", "bs_fallthrough",
    "bs_nonstacked", "bs_few"};
const std::array<const char *, 3> bitset_negative = {"bs_dense", "bs_wide",
                                                     "bs_shared_default"};

/* loop rotation can branch into the in-range arm instead of past it: that target before the shift and an
   out-of-range fallthrough ending in a return or a jump past the shift */
bool inverse_guard(const char *body, bool arm, size_t shift)
{
    const char *branch = "\\bjbe\\s";
    const char *jump = "\\bjmpq?\\s";
    if (arm) {
        branch = R"(\bb\.ls\s)";
        jump = "\\bb\\s";
    }
    Match m;
    size_t from = 0;
    while (found(branch, body, shift, from, &m)) {
        from = m.end;
        size_t token_end = m.end;
        while (body[token_end] && body[token_end] != ' ' &&
               body[token_end] != '\t' && body[token_end] != '\n')
            token_end++;
        char *label = static_cast<char *>(malloc(token_end - m.end + 1));
        memcpy(label, body + m.end, token_end - m.end);
        label[token_end - m.end] = 0;
        long target = label_position(body, label);
        free(label);
        if (target < 0 || !(token_end < static_cast<size_t>(target) &&
                            static_cast<size_t>(target) < shift))
            continue;
        size_t length = static_cast<size_t>(target) - token_end;
        const char *fall = body + token_end;
        if (found(R"(\bretq?\s*(?:\n|$))", fall, length, 0, &m))
            return true;
        Match exit;
        size_t at = 0;
        while (found(jump, fall, length, at, &exit)) {
            at = exit.end;
            size_t e = exit.end;
            while (fall[e] && e < length && fall[e] != ' ' && fall[e] != '\t' &&
                   fall[e] != '\n')
                e++;
            char *dest = static_cast<char *>(malloc(e - exit.end + 1));
            memcpy(dest, fall + exit.end, e - exit.end);
            dest[e - exit.end] = 0;
            long where = label_position(body, dest);
            free(dest);
            if (where >= 0 && static_cast<size_t>(where) > shift)
                return true;
        }
    }
    return false;
}

char *check_bitsets(const char *text, bool arm, bool enabled)
{
    const char *guard = "\\bja\\s";
    if (arm)
        guard = R"(\bb\.hi\b)";
    for (int pass = 0; pass < 2; pass++) {
        int count = static_cast<int>(bitset_positive.size());
        if (pass)
            count = static_cast<int>(bitset_negative.size());
        for (int i = 0; i < count; i++) {
            const char *name = bitset_positive[static_cast<size_t>(i)];
            if (pass)
                name = bitset_negative[static_cast<size_t>(i)];
            char *body = asm_function_body(text, name);
            if (!body)
                return text_format("missing probe %s", name);
            size_t length = strlen(body);
            Match first, again;
            const char *shift = "\\b(?:lsr|shrq?|shrl)\\s";
            bool any = found(shift, body, length, 0, &first);
            int shifts = 0;
            size_t from = 0;
            while (found(shift, body, length, from, &again)) {
                shifts++;
                from = again.end;
            }
            bool expected = enabled && !pass;
            if (any != expected)
                return text_format("%s: expected bitset=%d\n%s", name, expected,
                                   body);
            if (expected) {
                bool guarded = found(guard, body, first.begin, 0, &again);
                if (!guarded)
                    guarded = inverse_guard(body, arm, first.begin);
                /* (no branch: the guard chooses between the two answers) */
                if (!guarded && arm)
                    guarded = found(R"(\bcsel\s[^\n]*, (?:ls|hi)\b)", body,
                                    length, first.end, &again);
                /* (or the test of the bit depends on it: ccmp where `ls` holds) */
                if (!guarded && arm)
                    guarded = found(
                        R"(\bsubs\s+[wx]zr, [^\n]*\n\s*\.inst\s+0x7a[0-9a-f]{2}9)",
                        body, length, first.end, &again);
                if (shifts != 1 || !guarded)
                    return text_format(
                        "%s: missing unsigned guard before single shift\n%s",
                        name, body);
            }
        }
    }
    return nullptr;
}

/* ---- constant-control ---- */

char *check_constant_control(const char *text, bool arm, int level)
{
    if (level && matches(text, R"(\b(?:callq?|bl|b|jmpq?)\s+never_control\b)"))
        return text_format("O%d: retained unreachable never_control", level);
    struct Probe {
        const char *name, *symbol;
    };
    const std::array<Probe, 2> probes = {
        {{.name = "control_volatile", .symbol = "observed"},
         {.name = "control_atomic", .symbol = "atom"}}};
    for (const Probe &p : probes) {
        char *body = asm_function_body(text, p.name);
        if (!body)
            return text_format("missing probe %s", p.name);
        size_t length = strlen(body);
        bool memory_read = false;
        Match m, n;
        if (!arm) {
            char *direct =
                text_format(R"(\bmov(?:l|slq)\s+%s\(%%rip\))", p.symbol);
            char *addr =
                text_format(R"(\bleaq\s+%s\(%%rip\),\s*%%(\w+))", p.symbol);
            memory_read = found(direct, body, length, 0, &m);
            if (!memory_read && found(addr, body, length, 0, &m)) {
                char *name = static_cast<char *>(
                    malloc(m.group_end[1] - m.group_begin[1] + 1));
                memcpy(name, body + m.group_begin[1],
                       m.group_end[1] - m.group_begin[1]);
                name[m.group_end[1] - m.group_begin[1]] = 0;
                char *indirect = text_format(R"(\bmovl\s+\(%%%s\))", name);
                memory_read = found(indirect, body, length, 0, &n);
            }
        } else {
            char *adrp = text_format(R"(\badrp\s+x(\d+),\s*%s\b)", p.symbol);
            char *ldr = text_format(R"(\bldr\s+w\d+,\s*\[x\d+,\s*:lo12:%s\])",
                                    p.symbol);
            if (found(adrp, body, length, 0, &m)) {
                memory_read = found(ldr, body, length, 0, &n);
                char *number = static_cast<char *>(
                    malloc(m.group_end[1] - m.group_begin[1] + 1));
                memcpy(number, body + m.group_begin[1],
                       m.group_end[1] - m.group_begin[1]);
                number[m.group_end[1] - m.group_begin[1]] = 0;
                char *add = text_format(R"(\badd\s+x%s,\s*x%s,\s*:lo12:%s\b)",
                                        number, number, p.symbol);
                if (found(add, body, length, 0, &n)) {
                    int reg = atoi(number);
                    size_t from = 0;
                    Match w;
                    while (found("\\.inst\\s+0x([0-9a-f]+)", body, length, from,
                                 &w)) {
                        from = w.end;
                        char *word = static_cast<char *>(
                            malloc(w.group_end[1] - w.group_begin[1] + 1));
                        memcpy(word, body + w.group_begin[1],
                               w.group_end[1] - w.group_begin[1]);
                        word[w.group_end[1] - w.group_begin[1]] = 0;
                        unsigned long v = strtoul(word, nullptr, 16);
                        /* (ldar, and ldr: what a relaxed load needs) */
                        const unsigned long load = v & 0xfffffc00UL;
                        if ((load == 0x88dffc00UL || load == 0xb9400000UL) &&
                            static_cast<int>((v >> 5) & 31) == reg)
                            memory_read = true;
                    }
                }
            }
        }
        if (!memory_read)
            return text_format("%s: lost %s memory read\n%s", p.name, p.symbol,
                               body);
    }
    char *named = asm_function_body(text, "control_named_call");
    if (!named || !matches(named, R"(\b(?:callq?|bl|b|jmpq?)\s+strcmp\b)"))
        return text_dup("folded an ordinary user-defined strcmp call");
    return nullptr;
}

/* ---- slot-observable: a straight-line decoder of the stack cells' accesses ---- */

struct Val {
    int kind = 0; /* 0 unknown, 1 integer, 2 location */
    long long n = 0;
    int where = 0; /* location: 0 frame, 1 observed */
};

struct Reg {
    std::array<char, 16> name = {};
    Val value;
};

struct Access {
    bool store = false;
    int where = 0;
    long long offset = 0;
    Val value;
};

struct Decoder {
    common::vector<Reg> regs;
    common::vector<Access> accesses;
    bool arm = false;

    Val get(const char *name)
    {
        for (int i = 0; i < std::ssize(regs); i++)
            if (!strcmp(regs[i].name.data(), name))
                return regs[i].value;
        return {};
    }
    void set(const char *name, Val v)
    {
        for (int i = 0; i < std::ssize(regs); i++)
            if (!strcmp(regs[i].name.data(), name)) {
                regs[i].value = v;
                return;
            }
        Reg &r = regs.emplace_back();
        snprintf(r.name.data(), r.name.size(), "%s", name);
        r.value = v;
    }
};

Val integer(long long n)
{
    Val v;
    v.kind = 1;
    v.n = n;
    return v;
}

Val add_values(Val a, Val b)
{
    if (a.kind == 1 && b.kind == 1)
        return integer(a.n + b.n);
    if (a.kind == 2 && b.kind == 1) {
        a.n += b.n;
        return a;
    }
    if (b.kind == 2 && a.kind == 1) {
        b.n += a.n;
        return b;
    }
    return {};
}

char *stripped(const char *s, size_t length)
{
    while (length && (*s == ' ' || *s == '\t')) {
        s++;
        length--;
    }
    while (length && (s[length - 1] == ' ' || s[length - 1] == '\t' ||
                      s[length - 1] == '\r'))
        length--;
    char *r = static_cast<char *>(malloc(length + 1));
    memcpy(r, s, length);
    r[length] = 0;
    return r;
}

/* the register key: x86 `%eax` is rax, `r8d` r8; arm `w3` is x3 */
std::array<char, 16> reg_key(bool arm, const char *text)
{
    char *s = stripped(text, strlen(text));
    const char *p = s;
    while (*p == '%')
        p++;
    std::array<char, 16> out = {};
    snprintf(out.data(), out.size(), "%s", p);
    if (arm) {
        if (out[0] == 'w' && out[1] >= '0' && out[1] <= '9')
            out[0] = 'x';
    } else {
        const std::array<std::array<const char *, 2>, 8> aliases = {
            {{"eax", "rax"},
             {"edi", "rdi"},
             {"esi", "rsi"},
             {"edx", "rdx"},
             {"ecx", "rcx"},
             {"ebx", "rbx"},
             {"ebp", "rbp"},
             {"esp", "rsp"}}};
        for (const auto &a : aliases)
            if (!strcmp(out.data(), a[0]))
                snprintf(out.data(), out.size(), "%s", a[1]);
        size_t n = strlen(out.data());
        if (out[0] == 'r' && n >= 3 && out[n - 1] == 'd') {
            bool digits = true;
            for (size_t i = 1; i + 1 < n; i++)
                digits = digits && out[i] >= '0' && out[i] <= '9';
            if (digits)
                out[n - 1] = 0;
        }
    }
    free(s);
    return out;
}

bool parse_int(const char *s, long long *out)
{
    char *end = nullptr;
    long long v = strtoll(s, &end, 0);
    if (end == s || *end)
        return false;
    *out = v;
    return true;
}

Val value_of(Decoder *d, const char *text)
{
    char *s = stripped(text, strlen(text));
    Val v;
    if (s[0] == '$' || s[0] == '#') {
        long long n = 0;
        if (parse_int(s + 1, &n))
            v = integer(n);
    } else
        v = d->get(reg_key(d->arm, s).data());
    free(s);
    return v;
}

Val observed_location()
{
    Val v;
    v.kind = 2;
    v.where = 1;
    return v;
}

Val address_of(Decoder *d, const char *text)
{
    char *s = stripped(text, strlen(text));
    Val result;
    if (!d->arm) {
        /* `-?\d*\(%\w+\)` as a whole */
        const char *p = s;
        long long offset = 0;
        bool ok = false;
        const char *q = p;
        if (*q == '-')
            q++;
        while (*q >= '0' && *q <= '9')
            q++;
        if (q[0] == '(' && q[1] == '%') {
            const char *r = q + 2;
            while ((*r >= 'a' && *r <= 'z') || (*r >= '0' && *r <= '9') ||
                   *r == '_' || (*r >= 'A' && *r <= 'Z'))
                r++;
            if (r > q + 2 && r[0] == ')' && r[1] == 0) {
                ok = true;
                if (q > p && !(q == p + 1 && *p == '-')) {
                    offset = strtoll(p, nullptr, 10);
                }
                char *name = static_cast<char *>(
                    malloc(static_cast<size_t>(r - (q + 2)) + 1));
                memcpy(name, q + 2, static_cast<size_t>(r - (q + 2)));
                name[r - (q + 2)] = 0;
                result = add_values(d->get(reg_key(false, name).data()),
                                    integer(offset));
                free(name);
            }
        }
        if (!ok && strstr(s, "observed(%rip)"))
            result = observed_location();
    } else {
        if (strstr(s, ":lo12:observed"))
            result = observed_location();
        else if (s[0] == '[') {
            const char *r = s + 1;
            while ((*r >= 'a' && *r <= 'z') || (*r >= '0' && *r <= '9') ||
                   *r == '_')
                r++;
            long long offset = 0;
            bool ok = false;
            if (r > s + 1 && r[0] == ']' && r[1] == 0)
                ok = true;
            else if (r > s + 1 && !strncmp(r, ", #", 3)) {
                char *end = nullptr;
                offset = strtoll(r + 3, &end, 10);
                ok = end > r + 3 && end[0] == ']' && end[1] == 0;
            }
            if (ok) {
                char *name = static_cast<char *>(
                    malloc(static_cast<size_t>(r - (s + 1)) + 1));
                memcpy(name, s + 1, static_cast<size_t>(r - (s + 1)));
                name[r - (s + 1)] = 0;
                result = add_values(d->get(reg_key(true, name).data()),
                                    integer(offset));
                free(name);
            }
        }
    }
    free(s);
    return result;
}

void access_note(Decoder *d, bool store, Val location, Val value)
{
    if (location.kind != 2)
        return;
    Access &a = d->accesses.emplace_back();
    a.store = store;
    a.where = location.where;
    a.offset = location.n;
    a.value = value;
}

bool word_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

/* fields of an operand list: x86 split on every comma; arm on commas with no `]` before the next `[` */
void split_fields(bool arm, const char *operands, common::vector<char *> *out)
{
    size_t length = strlen(operands);
    size_t start = 0;
    for (size_t i = 0; i <= length; i++) {
        bool cut = i == length;
        if (!cut && operands[i] == ',') {
            cut = true;
            if (arm) {
                for (size_t k = i + 1; k < length; k++) {
                    if (operands[k] == '[')
                        break;
                    if (operands[k] == ']') {
                        cut = false;
                        break;
                    }
                }
            }
        }
        if (!cut)
            continue;
        out->push_back(stripped(operands + start, i - start));
        start = i + 1;
        if (arm)
            while (start < length &&
                   (operands[start] == ' ' || operands[start] == '\t'))
                start++;
        if (arm)
            i = start - 1;
    }
}

void decode(Decoder *d, const char *text)
{
    Val frame;
    frame.kind = 2;
    d->set("rsp", frame);
    d->set("sp", frame);
    for (const char *line_start = text; *line_start;) {
        const char *end = strchr(line_start, '\n');
        size_t length = strlen(line_start);
        if (end)
            length = static_cast<size_t>(end - line_start);
        char *line = stripped(line_start, length);
        line_start += length;
        if (end)
            line_start = end + 1;
        size_t n = strlen(line);
        if (!n || line[n - 1] == ':' || !strncmp(line, ".cfi", 4)) {
            free(line);
            continue;
        }
        if (!d->arm) {
            const char *p = line;
            if (!strncmp(p, "lock", 4) && (p[4] == ' ' || p[4] == '\t')) {
                p += 4;
                while (*p == ' ' || *p == '\t')
                    p++;
            }
            const char *q = p;
            while (word_char(*q))
                q++;
            if (q == p || (*q != ' ' && *q != '\t')) {
                free(line);
                continue;
            }
            char *op =
                static_cast<char *>(malloc(static_cast<size_t>(q - p) + 1));
            memcpy(op, p, static_cast<size_t>(q - p));
            op[q - p] = 0;
            while (*q == ' ' || *q == '\t')
                q++;
            common::vector<char *> fields;
            split_fields(false, q, &fields);
            if (!strcmp(op, "pushq"))
                d->set("rsp", add_values(d->get("rsp"), integer(-8)));
            if (std::ssize(fields) == 2) {
                const char *src = fields[0], *dst = fields[1];
                if (!strcmp(op, "movl")) {
                    access_note(d, false, address_of(d, src), {});
                    access_note(d, true, address_of(d, dst), value_of(d, src));
                }
                if (!strcmp(op, "movslq"))
                    access_note(d, false, address_of(d, src), {});
                if (!strcmp(op, "xchgl") || !strcmp(op, "xaddl")) {
                    access_note(d, true, address_of(d, dst), value_of(d, src));
                    if (!strcmp(op, "xaddl"))
                        access_note(d, false, address_of(d, dst), {});
                }
                if (dst[0] == '%') {
                    auto key = reg_key(false, dst);
                    if (!strcmp(op, "leaq"))
                        d->set(key.data(), address_of(d, src));
                    else if (!strncmp(op, "mov", 3))
                        d->set(key.data(), value_of(d, src));
                    else if (!strcmp(op, "addq") || !strcmp(op, "subq")) {
                        Val amount = value_of(d, src);
                        if (!strcmp(op, "subq") && amount.kind == 1)
                            amount.n = -amount.n;
                        d->set(key.data(),
                               add_values(d->get(key.data()), amount));
                    } else if (strcmp(op, "cmpq") && strcmp(op, "cmpl") &&
                               strcmp(op, "testq") && strcmp(op, "testl"))
                        d->set(key.data(), {});
                }
            }
            free(op);
        } else {
            if (!strncmp(line, ".inst", 5)) {
                const char *p = line + 5;
                while (*p == ' ' || *p == '\t')
                    p++;
                unsigned long word = strtoul(p, nullptr, 0);
                unsigned long opcode = word & 0xfffffc00UL;
                std::array<char, 8> base = {};
                snprintf(base.data(), base.size(), "x%lu", (word >> 5) & 31);
                /* (ldar, ldaxr, ldr; stlr, stlxr, str) */
                if (opcode == 0x88dffc00UL || opcode == 0x885ffc00UL ||
                    opcode == 0xb9400000UL)
                    access_note(d, false, d->get(base.data()), {});
                else if (opcode == 0x889ffc00UL || opcode == 0xb9000000UL ||
                         (word & 0xffe0fc00UL) == 0x8800fc00UL)
                    access_note(d, true, d->get(base.data()), {});
                free(line);
                continue;
            }
            const char *q = line;
            while (word_char(*q))
                q++;
            if (q == line || (*q != ' ' && *q != '\t')) {
                free(line);
                continue;
            }
            char *op =
                static_cast<char *>(malloc(static_cast<size_t>(q - line) + 1));
            memcpy(op, line, static_cast<size_t>(q - line));
            op[q - line] = 0;
            while (*q == ' ' || *q == '\t')
                q++;
            const char *operands = q;
            common::vector<char *> fields;
            split_fields(true, operands, &fields);
            bool memory_op = !strcmp(op, "str") || !strcmp(op, "stur") ||
                             !strcmp(op, "ldr") || !strcmp(op, "ldur");
            if (memory_op && std::ssize(fields) == 2) {
                const char *r = fields[0];
                bool load = op[0] == 'l';
                if (r[0] == 'w')
                    access_note(d, !load, address_of(d, fields[1]),
                                value_of(d, r));
                if (load)
                    d->set(reg_key(true, r).data(), {});
            } else if ((!strcmp(op, "mov") || !strcmp(op, "add") ||
                        !strcmp(op, "sub")) &&
                       std::ssize(fields) >= 2) {
                auto dst = reg_key(true, fields[0]);
                if (!strcmp(op, "mov"))
                    d->set(dst.data(), value_of(d, fields[1]));
                else if (std::ssize(fields) == 3) {
                    Val amount = value_of(d, fields[2]);
                    if (!strcmp(op, "sub") && amount.kind == 1)
                        amount.n = -amount.n;
                    d->set(dst.data(),
                           add_values(value_of(d, fields[1]), amount));
                }
            } else if (!strcmp(op, "stp") && !fields.empty() &&
                       !strcmp(fields[0], "x29") &&
                       strstr(operands, "[sp, #-16]!")) {
                d->set("sp", add_values(d->get("sp"), integer(-16)));
            } else if (!fields.empty() &&
                       (fields[0][0] == 'x' || fields[0][0] == 'w') &&
                       fields[0][1] >= '0' && fields[0][1] <= '9') {
                bool all = true;
                for (const char *c = fields[0] + 1; *c; c++)
                    all = all && *c >= '0' && *c <= '9';
                if (all)
                    d->set(reg_key(true, fields[0]).data(), {});
            }
            free(op);
        }
        free(line);
    }
}

int count_of(Decoder &d, bool store, int where, long long offset)
{
    int n = 0;
    for (int i = 0; i < std::ssize(d.accesses); i++)
        if (d.accesses[i].store == store && d.accesses[i].where == where &&
            d.accesses[i].offset == offset)
            n++;
    return n;
}

char *check_observable(const char *text, bool arm)
{
    char *volatile_body = asm_function_body(text, "volatile_cells");
    char *atomic_body = asm_function_body(text, "atomic_cells");
    if (!volatile_body || !atomic_body)
        return text_dup("missing probe function");
    Decoder v;
    v.arm = arm;
    decode(&v, volatile_body);
    int candidates = 0;
    long long second = 0;
    for (int i = 0; i < std::ssize(v.accesses); i++)
        if (v.accesses[i].store && v.accesses[i].where == 0 &&
            v.accesses[i].value.kind == 1 && v.accesses[i].value.n == 43) {
            candidates++;
            second = v.accesses[i].offset;
        }
    if (candidates != 1)
        return text_dup("missing/duplicated unread volatile store of 43");
    long long first = second - 4;
    if (count_of(v, true, 0, first) != 3)
        return text_dup("volatile cells[0] must retain three stores");
    if (count_of(v, false, 0, first) != 2)
        return text_dup("volatile cells[0] must retain two loads");
    if (count_of(v, true, 0, second) != 1)
        return text_dup("volatile cells[1] unread store must survive");
    if (count_of(v, true, 1, 0) != 1)
        return text_dup("missing global volatile result store");
    if (count_of(v, false, 1, 0) != 1)
        return text_dup("missing global volatile result load");
    Decoder a;
    a.arm = arm;
    decode(&a, atomic_body);
    bool kept = false;
    for (int i = 0; i < std::ssize(a.accesses); i++) {
        if (a.accesses[i].where != 0)
            continue;
        long long off = a.accesses[i].offset;
        if (count_of(a, true, 0, off) >= 3 && count_of(a, false, 0, off) >= 3)
            kept = true;
    }
    if (!kept)
        return text_dup("atomic cell lost store/load/RMW memory access");
    return nullptr;
}

/* ---- the cases ---- */

char *judge_contract(void *, const Instance &instance)
{
    Contracts *c = &instance.get(workspace);
    char *name = text_dup(instance.test);
    char *kind = strsep(&name, ":");
    char *target = strsep(&name, ":");
    char *variant = strsep(&name, ":");
    bool arm = is_arm(target);
    char *why = nullptr;
    if (!strcmp(kind, "opt-rules")) {
        /* variant: SOURCE@LEVEL */
        char *at = strchr(variant, '@');
        *at = 0;
        char *source = text_format("%s/src/test/vcc/%s", c->root, variant);
        char *assembly = assemble(c, target, atoi(at + 1), source, &why);
        if (!assembly)
            return why;
        return nullptr;
    }
    if (!strcmp(kind, "switch-bitsets")) {
        const int level = atoi(variant + 1);
        char *source = text_format("%s/src/test/vcc/switch_bitsets.c", c->root);
        char *assembly = assemble(c, target, level, source, &why);
        if (!assembly)
            return why;
        return check_bitsets(assembly, arm, level > 0);
    }
    if (!strcmp(kind, "constant-control")) {
        int level = atoi(variant + 1);
        char *source =
            text_format("%s/src/test/vcc/constant_control.c", c->root);
        char *assembly = assemble(c, target, level, source, &why);
        if (!assembly)
            return why;
        return check_constant_control(assembly, arm, level);
    }
    /* slot-observable: the probe, or its mutant without the unread store */
    bool mutant = !strncmp(variant, "mutant", 6);
    int level = atoi(variant + strlen(variant) - 1);
    char *source = text_format("%s/src/test/vcc/stack_cells.c", c->root);
    if (mutant) {
        size_t length = 0;
        char *text = file_text(source, &length);
        char *at = strstr(text, "cells[1] = 43;");
        if (!text || !at)
            return text_dup("missing unique mutation anchor");
        char *changed = text_format("%.*s/* unread volatile store deleted */%s",
                                    static_cast<int>(at - text), text,
                                    at + strlen("cells[1] = 43;"));
        char *dir = text_format("%s/build/vtest-observable", c->root);
        mkdir(dir, 0777);
        source = text_format("%s/mutant-%s-%d.c", dir, target, level);
        FILE *f = fopen(source, "wb");
        if (!f)
            return text_dup("cannot write the mutant");
        fputs(changed, f);
        fclose(f);
    }
    char *assembly = assemble(c, target, level, source, &why);
    if (!assembly)
        return why;
    char *problem = check_observable(assembly, arm);
    if (!mutant)
        return problem;
    if (!problem)
        return text_dup("deleted unread volatile store escaped contract");
    if (strcmp(problem, "missing/duplicated unread volatile store of 43"))
        return text_format("the mutant failed for another reason: %s", problem);
    return nullptr;
}

const std::array<const char *, 26> opt_sources = {
    "unsigned_pow2.c",       "signed_pow2.c",
    "integer_identities.c",  "branch_fallthrough.c",
    "while_backedge.c",      "unreachable_records.c",
    "register_locals.c",     "register_locals_setjmp.c",
    "record_copies.c",       "known_extensions.c",
    "switch_dispatch.c",     "switch_values.c",
    "tail_calls.c",          "unsigned_divconst.c",
    "unsigned_divconst64.c", "signed_divconst.c",
    "dead_results.c",        "multiply_constants.c",
    "integer_bit_rules.c",   "integer_cmp_bounds.c",
    "repeated_integer.c",    "double_unary.c",
    "local_value_reuse.c",   "integer_cmp_zero.c",
    "postfix_eval.c",        "unused_scalar_init.c"};

/* one case of the family: a test of its own that needs the workspace */
void declare(Collector &collector, char *id)
{
    collector.test(id).uses({workspace});
}

int run_contract(const Host &h, const Options &o, const char *name,
                 bool want_opt, bool want_bitsets, bool want_control,
                 bool want_observable)
{
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<Contracts, workspace_up>("workspace",
                                                                  FixtureSuite);
    for (const char *target : targets) {
        if (want_opt)
            for (const char *source : opt_sources)
                for (int level = 0; level < 4; level++)
                    declare(collector, text_format("opt-rules:%s:%s@%d", target,
                                                   source, level));
        if (want_bitsets) {
            for (int level = 0; level < 4; level++)
                declare(collector,
                        text_format("switch-bitsets:%s:O%d", target, level));
        }
        if (want_control)
            for (int level = 0; level < 4; level++)
                declare(collector,
                        text_format("constant-control:%s:O%d", target, level));
        if (want_observable)
            for (int level = 0; level < 4; level++) {
                declare(collector,
                        text_format("slot-observable:%s:O%d", target, level));
                declare(collector, text_format("slot-observable:%s:mutantO%d",
                                               target, level));
            }
    }
    return collector_run(name, collector, judge_contract, nullptr, o, true);
}

int run_bitsets(const Host &h, const Options &o)
{
    return run_contract(h, o, "switch-bitsets", false, true, false, false);
}
int run_control(const Host &h, const Options &o)
{
    return run_contract(h, o, "constant-control", false, false, true, false);
}
int run_observable(const Host &h, const Options &o)
{
    return run_contract(h, o, "slot-observable", false, false, false, true);
}
int run_opt_rules(const Host &h, const Options &o)
{
    return run_contract(h, o, "opt-rules-compile", true, false, false, false);
}

Suite bitsets_suite = {.name = "switch-bitsets",
                       .about =
                           "bounded switch membership: a guard and one shift",
                       .run = run_bitsets};
SuiteRegistration bitsets_registration(&bitsets_suite);
Suite control_suite = {.name = "constant-control",
                       .about =
                           "constant conditions, volatile and atomic loads",
                       .run = run_control};
SuiteRegistration control_registration(&control_suite);
Suite observable_suite = {
    .name = "slot-observable",
    .about = "volatile and atomic stack cells keep their accesses",
    .run = run_observable};
SuiteRegistration observable_registration(&observable_suite);
Suite opt_suite = {
    .name = "opt-rules-compile",
    .about = "the optimizer probes compile at -O0..3 for both targets",
    .run = run_opt_rules};
SuiteRegistration opt_registration(&opt_suite);

} // namespace

} // namespace vtest_suite
