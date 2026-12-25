// The builtin-consistency suite: the facts vcc keeps about each builtin of its C table agree
// (doc/PLAN-builtins.md; replaces src/scripts/vcc-builtins-consistency.py).  For every builtin of
// src/test/builtins/table.tsv (name, flags, signature, encoding; written once from the sources of the
// table) the suite runs v++, with no other compiler, per language (C, C++) and target (aarch64, x86-64):
//
//   has      __has_builtin(NAME)
//   call     a correctly typed call passes -fsyntax-only (the signature gives it, or a hand-written one)
//   compile  the call compiles to an object at -O0, -O1 and -O2
//   cexpr    a call on constant arguments is a constant expression, against __has_constexpr_builtin
//
// and asserts the invariants: claimed-not-callable, c-only-callable, not-compiled, crash (a signal ends
// the case), constexpr-claimed-not-folded, constexpr-folds-unclaimed, fold-c-only, fold-cxx-only.
// The violations that exist today are src/test/builtins/consistency-failures.txt, one line per
// `INVARIANT NAME LANGUAGE/TARGET[/LEVEL] [# what v++ said]`; the suite fails on a violation not listed and
// on a listed one that no longer happens (fix it, then `vtest builtin-consistency --bless`).
// One case per target, the probes of one translation unit of one-line items bisected on a failure.
#include "check.h"
#include "collector.h"
#include "port/fd.h"
#include "port/tree.h"
#include "regex.h"
#include <array>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

struct Row {
    char *name = nullptr;
    char *signature = nullptr;
    bool vcc_letters = true;
};

struct Sample {
    char *params_a = nullptr, *call_a = nullptr;
    char *params_b = nullptr, *call_b = nullptr;
    char *constant = nullptr;
    bool same = false; /* variant a is variant b */
    int row = 0;
    char *name = nullptr;
};

struct Observation {
    int status = 0; /* 0 ok, 1 error */
    char *detail = nullptr;
};

struct Found {
    char *key = nullptr; /* INVARIANT NAME TAG */
    char *detail = nullptr;
};

struct ConsistencyContext {
    char *root = nullptr;
    char *scratch = nullptr;
    common::vector<Row> rows;
    common::vector<Sample> samples;
    common::vector<char *>
        cxx_only_folds;           /* VFOLD_CXX rows of builtin-fold.inc */
    common::vector<char *> known; /* the lines of consistency-failures.txt */
    std::array<common::vector<Found>, 2> blessed;
    bool bless = false;
};

ConsistencyContext consistency;

const std::array<const char *, 2> targets = {"aarch64-linux-gnu",
                                             "x86_64-linux-gnu"};
const std::array<const char *, 2> shorts = {"arm64", "x86_64"};
const std::array<const char *, 2> languages = {"c", "c++"};

const char *const typedefs =
    "typedef float V4SF __attribute__((vector_size(16)));\n"
    "typedef char V16QI __attribute__((vector_size(16)));\n"
    "typedef int V4SI __attribute__((vector_size(16)));\n"
    "typedef long long V2DI __attribute__((vector_size(16)));\n"
    "typedef double V2DF __attribute__((vector_size(16)));\n"
    "typedef short V8HI __attribute__((vector_size(16)));\n"
    "#ifdef __cplusplus\n#define VB bool\n#define VWCHAR wchar_t\n#else\n"
    "#define VB _Bool\n#define VWCHAR __WCHAR_TYPE__\n#endif\n";

int prelude_lines()
{
    int n = 0;
    for (const char *p = typedefs; *p; p++)
        if (*p == '\n')
            n++;
    return n;
}

/* ------------------------------------------------------------ signatures */

struct Decoded {
    char *ret = nullptr;
    common::vector<char *> params;
    bool variadic = false;
    bool ok = false;
};

const char *vcc_letter(char c)
{
    switch (c) {
    case 'v':
        return "void";
    case 'b':
        return "VB";
    case 'C':
        return "unsigned char";
    case 'h':
        return "unsigned short";
    case 'i':
        return "int";
    case 'u':
        return "unsigned";
    case 'l':
        return "long";
    case 'L':
        return "unsigned long";
    case 'w':
        return "long long";
    case 'W':
        return "unsigned long long";
    case 'z':
        return "__SIZE_TYPE__";
    case 'd':
        return "double";
    case 'f':
        return "float";
    case 'e':
        return "_Float16";
    case 'F':
        return "V4SF";
    case 'c':
        return "char";
    case 'B':
        return "V16QI";
    case 'I':
        return "V4SI";
    case 'Q':
        return "V2DI";
    case 'E':
        return "V2DF";
    case 'N':
        return "short";
    case 'H':
        return "V8HI";
    case 'D':
        return "long double";
    case 'p':
        return "void *";
    case 'P':
        return "const void *";
    case 'R':
        return "unsigned long long *";
    case 's':
        return "char *";
    case 'S':
        return "const char *";
    case 'M':
        return "char *";
    case 'V':
        return "__builtin_va_list";
    default:
        return nullptr;
    }
}

Decoded decode_vcc(const char *sig)
{
    Decoded d;
    const char *r = vcc_letter(sig[0]);
    if (!r)
        return d;
    d.ret = text_dup(r);
    for (const char *p = sig + 1; *p; p++) {
        if (*p == '.') {
            d.variadic = true;
            break;
        }
        const char *t = vcc_letter(*p);
        if (!t)
            return d;
        d.params.push_back(text_dup(t));
    }
    d.ok = true;
    return d;
}

const char *clang_base(char c)
{
    switch (c) {
    case 'v':
        return "void";
    case 'b':
        return "VB";
    case 'c':
        return "char";
    case 's':
        return "short";
    case 'i':
        return "int";
    case 'f':
        return "float";
    case 'd':
        return "double";
    case 'z':
        return "__SIZE_TYPE__";
    case 'w':
        return "VWCHAR";
    case 'h':
        return "_Float16";
    case 'a':
        return "__builtin_va_list";
    case 'F':
    case 'J':
    case 'P':
        return "void";
    default:
        return nullptr;
    }
}

Decoded decode_clang(const char *sig)
{
    Decoded d;
    common::vector<char *> items;
    size_t i = 0, n = strlen(sig);
    while (i < n) {
        if (sig[i] == '.') {
            d.variadic = true;
            i++;
            continue;
        }
        int longs = 0;
        bool is_unsigned = false, complex_type = false, is_const = false;
        while (i < n && strchr("LUSIXW", sig[i])) {
            if (sig[i] == 'L')
                longs++;
            else if (sig[i] == 'U')
                is_unsigned = true;
            else if (sig[i] == 'X')
                complex_type = true;
            i++;
        }
        if (i >= n)
            return d;
        char base = sig[i++];
        char *text = nullptr;
        if (base == 'd' && longs) {
            text = text_dup("long double");
            longs = 0;
        } else if (base == 'i' && longs) {
            if (longs == 1)
                text = text_dup("long");
            else if (longs == 2)
                text = text_dup("long long");
            else if (longs == 3)
                text = text_dup("__int128");
            else
                return d;
        } else if (clang_base(base))
            text = text_dup(clang_base(base));
        else
            return d;
        if (is_unsigned)
            text = text_format("unsigned %s", text);
        if (complex_type)
            text = text_format("_Complex %s", text);
        while (i < n && strchr("*CDR&", sig[i])) {
            if (sig[i] == '*') {
                if (is_const)
                    text = text_format("const %s *", text);
                else
                    text = text_format("%s *", text);
                is_const = false;
            } else if (sig[i] == 'C')
                is_const = true;
            i++;
        }
        if (is_const)
            text = text_format("const %s", text);
        items.push_back(text);
    }
    if (items.empty())
        return d;
    d.ret = items[0];
    for (int k = 1; k < std::ssize(items); k++)
        d.params.push_back(items[k]);
    d.ok = true;
    return d;
}

/* ----------------------------------------------- generic ("." and "s") rows */

struct Generic {
    const char *pattern;
    const char *params;
    const char *call;
    const char *constant;
};

const std::array<Generic, 53> generics = {{
    {.pattern = "__builtin_(add|sub|mul)_overflow$",
     .params = "int a, int b, int *r",
     .call = "{N}(a, b, r)",
     .constant = "{N}(1, 2, (int *)0)"},
    {.pattern = "__builtin_[su](add|sub|mul)(l|ll)?_overflow$",
     .params = "{T} a, {T} b, {T} *r",
     .call = "{N}(a, b, r)",
     .constant = nullptr},
    {.pattern = "__builtin_(add|sub)c[bsl]?l?$",
     .params = "{T} a, {T} b, {T} c, {T} *r",
     .call = "{N}(a, b, c, r)",
     .constant = nullptr},
    {.pattern = "__atomic_load_n$",
     .params = "int *p",
     .call = "{N}(p, 5)",
     .constant = nullptr},
    {.pattern = "__atomic_(store|exchange)_n$",
     .params = "int *p, int v",
     .call = "{N}(p, v, 5)",
     .constant = nullptr},
    {.pattern = "__atomic_compare_exchange_n$",
     .params = "int *p, int *e, int v",
     .call = "{N}(p, e, v, 0, 5, 5)",
     .constant = nullptr},
    {.pattern = "__atomic_(load|store)$",
     .params = "int *p, int *r",
     .call = "{N}(p, r, 5)",
     .constant = nullptr},
    {.pattern = "__atomic_exchange$",
     .params = "int *p, int *v, int *r",
     .call = "{N}(p, v, r, 5)",
     .constant = nullptr},
    {.pattern = "__atomic_compare_exchange$",
     .params = "int *p, int *e, int *d",
     .call = "{N}(p, e, d, 0, 5, 5)",
     .constant = nullptr},
    {.pattern = "__atomic_(fetch_(add|sub|and|or|xor|nand|max|min)|(add|sub|"
                "and|or|xor|"
                "nand|max|min)_fetch)$",
     .params = "int *p, int v",
     .call = "{N}(p, v, 5)",
     .constant = nullptr},
    {.pattern = "__atomic_test_and_set$",
     .params = "char *p",
     .call = "{N}(p, 5)",
     .constant = nullptr},
    {.pattern = "__atomic_clear$",
     .params = "char *p",
     .call = "{N}(p, 5)",
     .constant = nullptr},
    {.pattern = "__c11_atomic_load$",
     .params = "_Atomic(int) *p",
     .call = "{N}(p, 5)",
     .constant = nullptr},
    {.pattern = "__c11_atomic_(store|exchange)$",
     .params = "_Atomic(int) *p, int v",
     .call = "{N}(p, v, 5)",
     .constant = nullptr},
    {.pattern = "__c11_atomic_fetch_\\w+$",
     .params = "_Atomic(int) *p, int v",
     .call = "{N}(p, v, 5)",
     .constant = nullptr},
    {.pattern = "__c11_atomic_compare_exchange_(strong|weak)$",
     .params = "_Atomic(int) *p, int *e, int v",
     .call = "{N}(p, e, v, 5, 5)",
     .constant = nullptr},
    {.pattern = "__c11_atomic_init$",
     .params = "_Atomic(int) *p, int v",
     .call = "{N}(p, v)",
     .constant = nullptr},
    {.pattern = "__sync_(fetch_and_(add|sub|and|or|xor|nand|max|min)|(add|sub|"
                "and|or|xor|"
                "nand)_and_fetch|"
                "lock_test_and_set|swap)(_\\d+)?$",
     .params = "int *p, int v",
     .call = "{N}(p, v)",
     .constant = nullptr},
    {.pattern = "__sync_fetch_and_(umax|umin)$",
     .params = "unsigned *p, unsigned v",
     .call = "{N}(p, v)",
     .constant = nullptr},
    {.pattern = "__sync_(val|bool)_compare_and_swap(_\\d+)?$",
     .params = "int *p, int o, int n",
     .call = "{N}(p, o, n)",
     .constant = nullptr},
    {.pattern = "__sync_lock_release(_\\d+)?$",
     .params = "int *p",
     .call = "{N}(p)",
     .constant = nullptr},
    {.pattern = "__sync_synchronize$",
     .params = "",
     .call = "{N}()",
     .constant = nullptr},
    {.pattern = "__builtin_elementwise_abs$",
     .params = "V4SI a",
     .call = "{N}(a)",
     .constant = nullptr},
    {.pattern = "__builtin_elementwise_(sqrt)$",
     .params = "V4SF a",
     .call = "{N}(a)",
     .constant = nullptr},
    {.pattern = "__builtin_elementwise_fma$",
     .params = "V4SF a",
     .call = "{N}(a, a, a)",
     .constant = nullptr},
    {.pattern = "__builtin_elementwise_(popcount|bitreverse|clzg|ctzg)$",
     .params = "V4SI a",
     .call = "{N}(a)",
     .constant = nullptr},
    {.pattern = "__builtin_elementwise_fsh[lr]$",
     .params = "V4SI a",
     .call = "{N}(a, a, a)",
     .constant = nullptr},
    {.pattern = "__builtin_(nondeterministic_value|reduce_\\w+)$",
     .params = "V4SI a",
     .call = "{N}(a)",
     .constant = nullptr},
    {.pattern = "__builtin_nontemporal_load$",
     .params = "int *p",
     .call = "{N}(p)",
     .constant = nullptr},
    {.pattern = "__builtin_nontemporal_store$",
     .params = "int *p",
     .call = "{N}(1, p)",
     .constant = nullptr},
    {.pattern = "__builtin_elementwise_\\w+$",
     .params = "V4SI a, V4SI b",
     .call = "{N}(a, b)",
     .constant = nullptr},
    {.pattern = "__builtin_(constant_p|classify_type)$",
     .params = "int a",
     .call = "{N}(a)",
     .constant = "{N}(1)"},
    {.pattern = "__builtin_(issignaling|isnan|isinf|isfinite|signbit|isinf_"
                "sign|isnormal|"
                "issubnormal|iszero)$",
     .params = "double a",
     .call = "{N}(a)",
     .constant = "{N}(1.0)"},
    /* the string compares take a control byte that must be a literal */
    {.pattern = "__builtin_ia32_pcmpistr\\w+128$",
     .params = "V16QI a, V16QI b",
     .call = "{N}(a, b, 12)",
     .constant = nullptr},
    {.pattern = "__builtin_ia32_pcmpestr\\w+128$",
     .params = "V16QI a, V16QI b",
     .call = "{N}(a, 3, b, 4, 12)",
     .constant = nullptr},
    {.pattern = "__builtin_isfpclass$",
     .params = "double a",
     .call = "{N}(a, 3)",
     .constant = "{N}(1.0, 3)"},
    {.pattern =
         "__builtin_(isgreater|isgreaterequal|isless|islessequal|islessgreater|"
         "isunordered)$",
     .params = "double a, double b",
     .call = "{N}(a, b)",
     .constant = "{N}(1.0, 2.0)"},
    {.pattern = "__builtin_fpclassify$",
     .params = "double a",
     .call = "{N}(0, 1, 2, 3, 4, a)",
     .constant = "{N}(0, 1, 2, 3, 4, 1.0)"},
    {.pattern = "__builtin_complex$",
     .params = "double a, double b",
     .call = "{N}(a, b)",
     .constant = nullptr},
    {.pattern = "__builtin_(conj|creal|cimag)$",
     .params = "_Complex double a",
     .call = "{N}(a)",
     .constant = nullptr},
    {.pattern = "__builtin_(conj|creal|cimag)f$",
     .params = "_Complex float a",
     .call = "{N}(a)",
     .constant = nullptr},
    {.pattern = "__builtin_(conj|creal|cimag)l$",
     .params = "_Complex long double a",
     .call = "{N}(a)",
     .constant = nullptr},
    {.pattern = "__builtin_(clzg|ctzg|popcountg)$",
     .params = "unsigned a",
     .call = "{N}(a)",
     .constant = "{N}(1u)"},
    {.pattern = "__builtin_stdc_(count_ones|trailing_zeros)$",
     .params = "unsigned a",
     .call = "{N}(a)",
     .constant = "{N}(1u)"},
    {.pattern = "__builtin_stdc_rotate_(left|right)$",
     .params = "unsigned a",
     .call = "{N}(a, 1u)",
     .constant = "{N}(1u, 1u)"},
    {.pattern = "__builtin_prefetch$",
     .params = "int *p",
     .call = "{N}(p)",
     .constant = nullptr},
    {.pattern = "__builtin_arm_rsr64$",
     .params = "",
     .call = "{N}(\"cntvct_el0\")",
     .constant = nullptr},
    {.pattern = "__builtin_assume_aligned$",
     .params = "int *p",
     .call = "{N}(p, 8)",
     .constant = nullptr},
    /* C++ converts no void * to the buffer's type, and moves complete objects */
    {.pattern = "__builtin_setjmp$",
     .params = "void **p",
     .call = "{N}(p)",
     .constant = nullptr},
    {.pattern = "__builtin_longjmp$",
     .params = "void **p",
     .call = "{N}(p, 1)",
     .constant = nullptr},
    {.pattern = "__builtin_trivially_relocate$",
     .params = "int *to, int *from, __SIZE_TYPE__ n",
     .call = "{N}(to, from, n)",
     .constant = nullptr},
    {.pattern = "__builtin_va_start$|__builtin_c23_va_start$",
     .params = "int n, ...",
     .call = "__builtin_va_list ap; {N}(ap, n); __builtin_va_end(ap)",
     .constant = nullptr},
    {.pattern = "__builtin_ms_va_start$",
     .params = "int n, ...",
     .call = "__builtin_ms_va_list ap; {N}(ap, n); __builtin_ms_va_end(ap)",
     .constant = nullptr},
}};

struct Special {
    const char *name;
    const char *reason;
};

const std::array<Special, 6> special_forms = {{
    {.name = "__builtin_counted_by_ref",
     .reason = "needs a flexible array member with counted_by"},
    {.name = "__builtin_os_log_format",
     .reason = "Darwin os_log buffer layout, no portable typed call"},
    {.name = "__builtin_os_log_format_buffer_size",
     .reason = "Darwin os_log, no portable typed call"},
    {.name = "__builtin_matrix_column_major_load",
     .reason = "needs a matrix type (-fenable-matrix)"},
    {.name = "__builtin_matrix_column_major_store",
     .reason = "needs a matrix type (-fenable-matrix)"},
    {.name = "__builtin_matrix_transpose",
     .reason = "needs a matrix type (-fenable-matrix)"},
}};

char *replace_marks(const char *text, const char *name, const char *first)
{
    if (!text)
        return nullptr;
    char *out = text_dup("");
    for (const char *p = text; *p;) {
        if (!strncmp(p, "{N}", 3)) {
            out = text_format("%s%s", out, name);
            p += 3;
        } else if (!strncmp(p, "{T}", 3)) {
            out = text_format("%s%s", out, first);
            p += 3;
        } else {
            out = text_format("%s%c", out, *p);
            p++;
        }
    }
    return out;
}

bool vector_type(const char *t)
{
    bool found = false;
    for (const char *v : std::array<const char *, 6>{"V4SF", "V16QI", "V4SI",
                                                     "V2DI", "V2DF", "V8HI"})
        if (!strcmp(t, v))
            found = true;
    return found;
}

char *literal(const char *type)
{
    if (vector_type(type) || !strcmp(type, "__builtin_va_list"))
        return nullptr;
    size_t n = strlen(type);
    if (n && type[n - 1] == '*')
        return text_format("(%s)0", type);
    for (const char *f : std::array<const char *, 4>{"float", "double",
                                                     "long double", "_Float16"})
        if (!strcmp(type, f))
            return text_format("(%s)1.5", type);
    return text_format("(%s)1", type);
}

bool scalar_return(const char *t)
{
    for (const char *s : std::array<const char *, 16>{
             "VB", "unsigned char", "unsigned short", "int", "unsigned", "long",
             "unsigned long", "long long", "unsigned long long",
             "__SIZE_TYPE__", "double", "float", "_Float16", "char", "short",
             "long double"})
        if (!strcmp(t, s))
            return true;
    return !strcmp(t, "VWCHAR");
}

char *join(const common::vector<char *> &items, const char *separator)
{
    char *out = text_dup("");
    for (int i = 0; i < std::ssize(items); i++) {
        if (i)
            out = text_format("%s%s", out, separator);
        out = text_format("%s%s", out, items[i]);
    }
    return out;
}

bool cxx_only_fold(const char *name)
{
    for (int i = 0; i < std::ssize(consistency.cxx_only_folds); i++)
        if (!strcmp(consistency.cxx_only_folds[i], name))
            return true;
    return false;
}

bool name_matches(const char *name, const char *pattern)
{
    const char *why = nullptr;
    Regex *r = regex_compile(pattern, &why);
    if (!r)
        return false;
    return regex_match(r, name, strlen(name));
}

/* the sample of a row; false with nothing set when the row has no typed call */
bool sample_build(const Row &row, int index, Sample *out)
{
    for (const Special &s : special_forms)
        if (!strcmp(s.name, row.name))
            return false;
    Decoded d;
    if (row.vcc_letters)
        d = decode_vcc(row.signature);
    else
        d = decode_clang(row.signature);
    if (!d.ok)
        return false;
    const char *first = "int";
    if (!d.params.empty())
        first = d.params[0];
    for (const Generic &g : generics) {
        const char *why = nullptr;
        Regex *r = regex_compile(g.pattern, &why);
        if (!r)
            continue;
        if (!regex_match(r, row.name, strlen(row.name)))
            continue;
        out->params_a = out->params_b =
            replace_marks(g.params, row.name, first);
        out->call_a = out->call_b = replace_marks(g.call, row.name, first);
        out->constant = replace_marks(g.constant, row.name, first);
        out->same = true;
        out->row = index;
        out->name = row.name;
        return true;
    }
    const char *sig = row.signature;
    size_t sn = strlen(sig);
    bool generic_sig = false;
    for (const char *g : std::array<const char *, 8>{"v.", "s.", "i.", "u.",
                                                     "d.", "f.", "D.", "p."})
        if (!strcmp(sig, g))
            generic_sig = true;
    if (generic_sig || (!d.params.empty() && !strcmp(d.params[0], "void")) ||
        strstr(sig, ".."))
        return false;
    (void)sn;
    common::vector<char *> params, args, constants, plain, declared;
    bool all_constants = true;
    for (int k = 0; k < std::ssize(d.params); k++) {
        const char *t = d.params[k];
        params.push_back(text_format("%s p%d", t, k));
        plain.push_back(text_format("p%d", k));
        char *value = literal(t);
        if (!value) {
            args.push_back(text_format("p%d", k));
            declared.push_back(params[k]);
            constants.push_back(nullptr);
            all_constants = false;
            continue;
        }
        if (!strcmp(t, "const char *") &&
            name_matches(row.name, "__builtin_nans?[fl]?"))
            constants.push_back(
                text_dup("\"\"")); /* a payload is no constant */
        else if (!strcmp(t, "const char *") || !strcmp(t, "const void *"))
            constants.push_back(text_dup("\"abc\""));
        else if (!strcmp(t, "const wchar_t *") || !strcmp(t, "const VWCHAR *"))
            constants.push_back(text_dup("L\"abc\""));
        else
            constants.push_back(value);
        args.push_back(value);
    }
    if (d.variadic) {
        args.push_back(text_dup("1"));
        plain.push_back(text_dup("1"));
        constants.push_back(text_dup("1"));
    }
    out->constant = nullptr;
    if (all_constants && scalar_return(d.ret)) {
        common::vector<char *> cs;
        for (int k = 0; k < std::ssize(constants); k++)
            cs.push_back(constants[k]);
        out->constant = text_format("%s(%s)", row.name, join(cs, ", "));
    }
    out->params_a = join(declared, ", ");
    out->call_a = text_format("%s(%s)", row.name, join(args, ", "));
    out->params_b = join(params, ", ");
    out->call_b = text_format("%s(%s)", row.name, join(plain, ", "));
    out->same = false;
    out->row = index;
    out->name = row.name;
    return true;
}

/* ---------------------------------------------------------------- running */

struct Probe1 {
    int status = 0; /* 0 ok, 1 error */
    common::vector<int> error_lines;
    common::vector<char *> error_messages;
    char *last = nullptr;
};

int probe_counter = 0;

Probe1 vxx_run_source(int target, const char *language, int level, bool syntax,
                      const char *source)
{
    const char *suffix = ".c";
    if (!strcmp(language, "c++"))
        suffix = ".cpp";
    char *path = text_format("%s/bc-%d-%d%s", consistency.scratch, target,
                             probe_counter++, suffix);
    FILE *f = fopen(path, "wb");
    if (!f)
        abort();
    fputs(source, f);
    fclose(f);
    common::vector<char *> args;
    args.push_back(
        text_format("--target=%s", targets[static_cast<size_t>(target)]));
    if (target == 1) {
        args.push_back(text_dup("-msse4.2"));
        args.push_back(text_dup("-mcrc32"));
        args.push_back(text_dup("-mfma"));
    }
    for (const char *a : std::array<const char *, 3>{"-x", language, "-w"})
        args.push_back(text_dup(a));
    args.push_back(text_dup("-ferror-limit=0"));
    if (syntax)
        args.push_back(text_dup("-fsyntax-only"));
    else {
        args.push_back(text_dup("-c"));
        args.push_back(text_format("-O%d", level));
        args.push_back(text_dup("-o"));
        args.push_back(text_dup(port::NULL_DEVICE));
    }
    args.push_back(path);
    char *err = nullptr;
    int status = compile_capture(consistency.scratch, args.data(),
                                 static_cast<int>(args.size()), &err, nullptr);
    unlink(path);
    if (status != 0 && status != 1) {
        fprintf(stderr, "crash: exit %d on %s\n", status, source);
        _exit(3);
    }
    Probe1 r;
    r.status = status;
    for (const char *line = err; line && *line;) {
        const char *eol = strchr(line, '\n');
        const char *next = nullptr;
        size_t n = strlen(line);
        if (eol) {
            n = static_cast<size_t>(eol - line);
            next = eol + 1;
        }
        const char *e = strstr(line, ": error: ");
        if (e && e < line + n) {
            /* ...:LINE:COL: error: MESSAGE */
            const char *p = e;
            while (p > line && isdigit(static_cast<unsigned char>(p[-1])))
                p--;
            if (p > line && p < e && p[-1] == ':') {
                const char *l = p - 1;
                const char *s = l;
                while (s > line && isdigit(static_cast<unsigned char>(s[-1])))
                    s--;
                if (s < l) {
                    int ln = atoi(s);
                    bool seen = false;
                    for (int k = 0; k < std::ssize(r.error_lines); k++)
                        if (r.error_lines[k] == ln)
                            seen = true;
                    if (!seen) {
                        r.error_lines.push_back(ln);
                        r.error_messages.push_back(text_format(
                            "%.*s", static_cast<int>(line + n - (e + 9)),
                            e + 9));
                    }
                }
            }
        }
        if (n)
            r.last = text_format("%.*s", static_cast<int>(n), line);
        line = next;
    }
    return r;
}

struct Batch {
    int target = 0;
    const char *language = "c";
    int level = 0;
    bool syntax = true;
    bool refusals = false;
    common::vector<char *> *lines = nullptr; /* by key index */
    common::vector<Observation> *result = nullptr;
};

void probe_go(Batch &b, common::vector<int> keys)
{
    if (keys.empty())
        return;
    char *source = text_dup(typedefs);
    for (int i = 0; i < std::ssize(keys); i++)
        source = text_format("%s%s\n", source, (*b.lines)[keys[i]]);
    Probe1 r = vxx_run_source(b.target, b.language, b.level, b.syntax, source);
    if (r.status == 0) {
        for (int i = 0; i < std::ssize(keys); i++)
            (*b.result)[keys[i]].status = 0;
        return;
    }
    if (std::ssize(keys) == 1) {
        Observation &o = (*b.result)[keys[0]];
        o.status = 1;
        if (!r.error_messages.empty())
            o.detail = r.error_messages[0];
        else if (r.last)
            o.detail = r.last;
        return;
    }
    int pre = prelude_lines();
    bool within = !r.error_lines.empty();
    for (int i = 0; i < std::ssize(r.error_lines); i++)
        if (!(r.error_lines[i] > pre &&
              r.error_lines[i] <= pre + static_cast<int>(keys.size())))
            within = false;
    if (b.syntax && within) {
        common::vector<int> rest;
        for (int i = 0; i < std::ssize(keys); i++) {
            int line = pre + 1 + i;
            int at = -1;
            for (int k = 0; k < std::ssize(r.error_lines); k++)
                if (r.error_lines[k] == line)
                    at = k;
            if (at >= 0) {
                Observation &o = (*b.result)[keys[i]];
                o.status = 1;
                o.detail = r.error_messages[at];
            } else
                rest.push_back(keys[i]);
        }
        if (b.refusals && !strcmp(b.language, "c++"))
            probe_go(b, rest);
        else
            for (int i = 0; i < std::ssize(rest); i++)
                (*b.result)[rest[i]].status = 0;
        return;
    }
    int middle = static_cast<int>(keys.size()) / 2;
    common::vector<int> left, right;
    for (int i = 0; i < std::ssize(keys); i++) {
        if (i < middle)
            left.push_back(keys[i]);
        else
            right.push_back(keys[i]);
    }
    probe_go(b, left);
    probe_go(b, right);
}

/* the probes of NAMES (indices into the samples), each line a one-line item; the result by sample index */
void probe(int target, const char *language, int level, bool syntax,
           bool refusals, common::vector<char *> &lines,
           common::vector<int> &keys, common::vector<Observation> *result)
{
    Batch b;
    b.target = target;
    b.language = language;
    b.level = level;
    b.syntax = syntax;
    b.refusals = refusals;
    b.lines = &lines;
    b.result = result;
    probe_go(b, keys);
}

char *special_wrapper(int index, const char *params, const char *call)
{
    return text_format("void f%d(%s) { %s; }", index, params, call);
}

struct Has {
    bool builtin = false;
    bool constexpr_builtin = false;
};

void has_builtins(int target, const char *language, common::vector<Has> *out)
{
    char *source = text_dup("");
    for (int i = 0; i < std::ssize(consistency.rows); i++)
        source = text_format(
            "%s%d __has_builtin(%s) __has_constexpr_builtin(%s)\n", source, i,
            consistency.rows[i].name, consistency.rows[i].name);
    const char *suffix = ".c";
    if (!strcmp(language, "c++"))
        suffix = ".cpp";
    char *path =
        text_format("%s/has-%d%s", consistency.scratch, target, suffix);
    FILE *f = fopen(path, "wb");
    fputs(source, f);
    fclose(f);
    common::vector<char *> args;
    args.push_back(
        text_format("--target=%s", targets[static_cast<size_t>(target)]));
    if (target == 1) {
        args.push_back(text_dup("-msse4.2"));
        args.push_back(text_dup("-mcrc32"));
        args.push_back(text_dup("-mfma"));
    }
    for (const char *a :
         std::array<const char *, 5>{"-x", language, "-E", "-P", "-w"})
        args.push_back(text_dup(a));
    args.push_back(path);
    char *err = nullptr, *text = nullptr;
    compile_capture(consistency.scratch, args.data(),
                    static_cast<int>(args.size()), &err, &text);
    unlink(path);
    int n = 0;
    for (const char *line = text; line && *line;) {
        const char *eol = strchr(line, '\n');
        const char *next = nullptr;
        if (eol)
            next = eol + 1;
        size_t line_length = strlen(line);
        if (eol)
            line_length = static_cast<size_t>(eol - line);
        char *copy = text_format("%.*s", static_cast<int>(line_length), line);
        char *rest = copy;
        std::array<char *, 3> w = {};
        size_t k = 0;
        for (char *tok = nullptr; (tok = strsep(&rest, " \t"));)
            if (*tok && k < w.size())
                w[k++] = tok;
        if (k == 3) {
            Has &h = out->emplace_back();
            h.builtin = atoi(w[1]) != 0;
            h.constexpr_builtin = atoi(w[2]) != 0;
            n++;
        }
        line = next;
    }
    if (n != std::ssize(consistency.rows)) {
        fprintf(stderr, "__has_builtin query failed for %s %s: %s\n",
                targets[static_cast<size_t>(target)], language, err);
        _exit(3);
    }
}

void found_add(common::vector<Found> *found, const char *invariant,
               const char *name, const char *tag, const char *detail)
{
    char *key = text_format("%s %s %s", invariant, name, tag);
    for (int i = 0; i < std::ssize(*found); i++)
        if (!strcmp((*found)[i].key, key))
            return;
    Found &f = found->emplace_back();
    f.key = key;
    f.detail = text_dup("");
    if (detail)
        f.detail = text_dup(detail);
}

/* every observation of one target and the violations among them */
void observe_target(int target, common::vector<Found> *found)
{
    int count = static_cast<int>(consistency.samples.size());
    const char *shortname = shorts[static_cast<size_t>(target)];
    common::vector<int> all;
    for (int i = 0; i < count; i++)
        all.push_back(i);
    std::array<std::array<common::vector<Observation>, 2>, 2>
        calls; /* [language][a|b] */
    std::array<common::vector<Observation>, 2> folds;
    std::array<common::vector<Has>, 2> has;
    std::array<std::array<common::vector<Observation>, 3>, 2> compiled;
    for (size_t l = 0; l < 2; l++) {
        has_builtins(target, languages[l], &has[l]);
        for (size_t variant = 0; variant < 2; variant++) {
            common::vector<char *> lines;
            for (int i = 0; i < count; i++) {
                const Sample &s = consistency.samples[i];
                if (variant == 0)
                    lines.push_back(special_wrapper(i, s.params_a, s.call_a));
                else
                    lines.push_back(special_wrapper(i, s.params_b, s.call_b));
                calls[l][variant].emplace_back();
            }
            probe(target, languages[l], 0, true, true, lines, all,
                  &calls[l][variant]);
        }
        common::vector<char *> fold_lines;
        common::vector<int> fold_keys;
        for (int i = 0; i < count; i++) {
            fold_lines.push_back(nullptr);
            folds[l].emplace_back();
        }
        int position = 0;
        for (int i = 0; i < count; i++) {
            const Sample &s = consistency.samples[i];
            if (!s.constant)
                continue;
            /* compared with itself, not cast: an infinity or a NaN has no long */
            if (l == 0) {
                fold_lines[i] = text_format(
                    "_Static_assert((((%s) == (%s)) + 1) != 0, \"\");",
                    s.constant, s.constant);
            } else {
                /* the overflow builtins write through a pointer: a constant
                   expression only on a local of the call's own */
                const char *k = s.constant;
                if (name_matches(s.name, "__builtin_(add|sub|mul)_overflow"))
                    k = text_format("[]{ int r; return %s(1, 2, &r); }()",
                                    s.name);
                fold_lines[i] =
                    text_format("constexpr long c%d = (long)((%s) == (%s));",
                                position, k, k);
            }
            fold_keys.push_back(i);
            position++;
        }
        probe(target, languages[l], 0, true, true, fold_lines, fold_keys,
              &folds[l]);
    }
    for (size_t l = 0; l < 2; l++) {
        for (size_t level = 0; level < 3; level++) {
            common::vector<char *> first, second;
            common::vector<int> first_keys, second_keys;
            for (int i = 0; i < count; i++) {
                first.push_back(nullptr);
                second.push_back(nullptr);
                compiled[l][level].emplace_back();
            }
            for (int i = 0; i < count; i++) {
                const Sample &s = consistency.samples[i];
                bool a_ok = calls[l][0][i].status == 0;
                bool b_ok = calls[l][1][i].status == 0;
                if (b_ok) {
                    first[i] = special_wrapper(i, s.params_b, s.call_b);
                    first_keys.push_back(i);
                    if (a_ok && !s.same) {
                        second[i] = special_wrapper(i, s.params_a, s.call_a);
                        second_keys.push_back(i);
                    }
                } else if (a_ok) {
                    first[i] = special_wrapper(i, s.params_a, s.call_a);
                    first_keys.push_back(i);
                }
            }
            probe(target, languages[l], static_cast<int>(level), false, false,
                  first, first_keys, &compiled[l][level]);
            common::vector<int> retry;
            for (int k = 0; k < std::ssize(second_keys); k++)
                if (compiled[l][level][second_keys[k]].status != 0)
                    retry.push_back(second_keys[k]);
            common::vector<Observation> again;
            for (int i = 0; i < count; i++)
                again.emplace_back();
            probe(target, languages[l], static_cast<int>(level), false, false,
                  second, retry, &again);
            for (int k = 0; k < std::ssize(retry); k++)
                if (again[retry[k]].status == 0)
                    compiled[l][level][retry[k]] = again[retry[k]];
        }
    }
    /* the violations */
    common::vector<char> callable_flags; /* [language * count + i] */
    for (int i = 0; i < 2 * count; i++)
        callable_flags.push_back(0);
    for (size_t l = 0; l < 2; l++) {
        for (int i = 0; i < count; i++) {
            const Sample &s = consistency.samples[i];
            bool ok = calls[l][0][i].status == 0 || calls[l][1][i].status == 0;
            callable_flags[static_cast<int>(l) * count + i] = ok;
            if (has[l][s.row].builtin && !ok) {
                found_add(found, "claimed-not-callable", s.name,
                          text_format("%s/%s", languages[l], shortname),
                          calls[l][0][i].detail);
            }
        }
    }
    for (int i = 0; i < count; i++)
        if (callable_flags[i] && !callable_flags[count + i])
            found_add(found, "c-only-callable", consistency.samples[i].name,
                      text_format("c++/%s", shortname), calls[1][0][i].detail);
    for (size_t l = 0; l < 2; l++)
        for (size_t level = 0; level < 3; level++)
            for (int i = 0; i < count; i++) {
                const Observation &o = compiled[l][level][i];
                bool attempted =
                    calls[l][0][i].status == 0 || calls[l][1][i].status == 0;
                if (attempted && o.status != 0)
                    found_add(found, "not-compiled",
                              consistency.samples[i].name,
                              text_format("%s/%s/O%d", languages[l], shortname,
                                          static_cast<int>(level)),
                              o.detail);
            }
    common::vector<char>
        folded; /* 0 unknown, 1 folds, 2 does not, per [language * count + i] */
    for (int i = 0; i < 2 * count; i++)
        folded.push_back(0);
    for (size_t l = 0; l < 2; l++)
        for (int i = 0; i < count; i++) {
            const Sample &s = consistency.samples[i];
            if (!s.constant)
                continue;
            if (!callable_flags[static_cast<int>(l) * count + i])
                continue;
            bool ok = folds[l][i].status == 0;
            folded[static_cast<int>(l) * count + i] = 2;
            if (ok)
                folded[static_cast<int>(l) * count + i] = 1;
            bool claim = has[l][s.row].constexpr_builtin;
            const char *tag = text_format("%s/%s", languages[l], shortname);
            if (claim && !ok)
                found_add(found, "constexpr-claimed-not-folded", s.name, tag,
                          folds[l][i].detail);
            if (!claim && ok)
                found_add(found, "constexpr-folds-unclaimed", s.name, tag,
                          nullptr);
        }
    for (int i = 0; i < count; i++) {
        char c = folded[i], x = folded[count + i];
        if (!c || !x || c == x)
            continue;
        if (c == 1)
            found_add(found, "fold-c-only", consistency.samples[i].name,
                      text_format("c++/%s", shortname), nullptr);
        else if (!cxx_only_fold(consistency.samples[i].name))
            found_add(found, "fold-cxx-only", consistency.samples[i].name,
                      text_format("c/%s", shortname), nullptr);
    }
}

/* the key of a line of the known list: the part before ` # ` */
char *known_key(const char *line)
{
    const char *hash = strstr(line, " # ");
    size_t n = strlen(line);
    if (hash)
        n = static_cast<size_t>(hash - line);
    return text_format("%.*s", static_cast<int>(n), line);
}

bool key_has_target(const char *key, const char *shortname)
{
    /* INVARIANT NAME LANGUAGE/TARGET[/LEVEL] */
    const char *s = strrchr(key, ' ');
    if (!s)
        return false;
    s++;
    const char *slash = strchr(s, '/');
    if (!slash)
        return false;
    slash++;
    size_t n = strlen(shortname);
    return !strncmp(slash, shortname, n) && (slash[n] == '/' || !slash[n]);
}

void problem_add(char **problems, char *piece)
{
    if (*problems)
        *problems = text_format("%s; %s", *problems, piece);
    else
        *problems = piece;
}

char *judge_consistency(void *, const Instance &instance)
{
    int index = instance.index;
    common::vector<Found> found;
    observe_target(index, &found);
    const char *shortname = shorts[static_cast<size_t>(index)];
    if (consistency.bless) {
        for (int i = 0; i < std::ssize(found); i++)
            consistency.blessed[static_cast<size_t>(index)].push_back(found[i]);
        return nullptr;
    }
    char *problems = nullptr;
    int bad = 0;
    for (int i = 0; i < std::ssize(found) && bad < 20; i++) {
        bool listed = false;
        for (int k = 0; k < std::ssize(consistency.known); k++)
            if (!strcmp(known_key(consistency.known[k]), found[i].key))
                listed = true;
        if (!listed) {
            problem_add(&problems, text_format("NEW %s", found[i].key));
            bad++;
        }
    }
    for (int k = 0; k < std::ssize(consistency.known) && bad < 20; k++) {
        char *key = known_key(consistency.known[k]);
        if (!key_has_target(key, shortname))
            continue;
        bool now = false;
        for (int i = 0; i < std::ssize(found); i++)
            if (!strcmp(found[i].key, key))
                now = true;
        if (!now) {
            problem_add(&problems,
                        text_format("STALE %s (passes now: --bless)", key));
            bad++;
        }
    }
    return problems;
}

/* the table.tsv rows: NAME TAB FLAGS TAB SIGNATURE TAB ENCODING */
bool table_read(const char *path)
{
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return false;
    for (char *line = text; line && *line;) {
        char *eol = strchr(line, '\n');
        char *next = nullptr;
        if (eol) {
            *eol = 0;
            next = eol + 1;
        }
        if (*line != '#' && *line) {
            std::array<char *, 4> f = {};
            size_t k = 0;
            char *rest = line;
            while (k < f.size() && rest) {
                f[k++] = rest;
                char *tab = strchr(rest, '\t');
                rest = nullptr;
                if (tab) {
                    *tab = 0;
                    rest = tab + 1;
                }
            }
            if (k == 4) {
                Row &r = consistency.rows.emplace_back();
                r.name = text_dup(f[0]);
                r.signature = text_dup(f[2]);
                r.vcc_letters = f[3][0] == 'v';
            }
        }
        line = next;
    }
    return !consistency.rows.empty();
}

int run_consistency(const Host &h, const Options &o)
{
    consistency.root = text_dup(h.source_root);
    consistency.bless = o.bless;
    char *scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        scratch = text_dup(o.out_directory);
    consistency.scratch = text_format("%s/builtin-consistency", scratch);
    if (!port::tree_make(consistency.scratch))
        return 1;
    char *table = text_format("%s/src/test/builtins/table.tsv", h.source_root);
    if (!table_read(table)) {
        fprintf(stderr, "cannot read %s\n", table);
        return 1;
    }
    for (int i = 0; i < std::ssize(consistency.rows); i++) {
        Sample s;
        if (sample_build(consistency.rows[i], i, &s))
            consistency.samples.push_back(s);
    }
    char *fold_path =
        text_format("%s/src/include/frontend/builtin-fold.inc", h.source_root);
    size_t fold_length = 0;
    char *fold_text = file_text(fold_path, &fold_length);
    if (!fold_text) {
        fprintf(stderr, "cannot read %s\n", fold_path);
        return 1;
    }
    for (char *line = fold_text; line && *line;) {
        char *eol = strchr(line, '\n');
        char *next = nullptr;
        if (eol) {
            *eol = 0;
            next = eol + 1;
        }
        if (!strncmp(line, "BUILTIN_FOLD(\"", 14) &&
            strstr(line, "VFOLD_CXX)")) {
            char *name = line + 14;
            char *end = strchr(name, '"');
            if (end) {
                *end = 0;
                consistency.cxx_only_folds.push_back(name);
            }
        }
        line = next;
    }
    char *failures = text_format(
        "%s/src/test/builtins/consistency-failures.txt", h.source_root);
    size_t length = 0;
    char *text = file_text(failures, &length);
    if (!text) {
        fprintf(stderr, "cannot read %s\n", failures);
        return 1;
    }
    for (char *line = text; line && *line;) {
        char *eol = strchr(line, '\n');
        char *next = nullptr;
        if (eol) {
            *eol = 0;
            next = eol + 1;
        }
        if (*line && *line != '#')
            consistency.known.push_back(line);
        line = next;
    }
    Collector collector;
    collector.test("arm64");
    collector.test("x86_64");
    int status = collector_run("builtin-consistency", collector,
                               judge_consistency, nullptr, o, !o.bless);
    if (o.bless && !o.list) {
        common::vector<Found> all;
        for (auto &t : consistency.blessed)
            for (int i = 0; i < std::ssize(t); i++)
                all.push_back(t[i]);
        /* sorted as the tuple (invariant, name, tag): the key text orders the same */
        for (int a = 1; a < std::ssize(all); a++)
            for (int b = a; b > 0 && strcmp(all[b - 1].key, all[b].key) > 0;
                 b--) {
                Found t = all[b];
                all[b] = all[b - 1];
                all[b - 1] = t;
            }
        FILE *f = fopen(failures, "wb");
        if (!f)
            return 1;
        fputs("# Known violations of vtest builtin-consistency: "
              "INVARIANT NAME LANGUAGE/TARGET[/LEVEL] [# what vxx said].\n"
              "# The suite fails on a violation not listed here and on a "
              "listed one that no longer happens: fix it, then\n"
              "# `vtest builtin-consistency --bless` in the same commit. "
              " Never add a line to hide a regression.\n"
              "# The text after # is informational and not compared.\n",
              f);
        for (int i = 0; i < std::ssize(all); i++) {
            char *detail = text_dup(all[i].detail);
            for (char *p = detail; *p; p++)
                if (*p == '\n')
                    *p = ' ';
            if (strlen(detail) > 150)
                detail[150] = 0;
            if (*detail)
                fprintf(f, "%s # %s\n", all[i].key, detail);
            else
                fprintf(f, "%s\n", all[i].key);
        }
        fclose(f);
        return 0;
    }
    return status;
}

Suite consistency_suite = {.name = "builtin-consistency",
                           .covers = "src/test/builtins",
                           .about = "vcc's builtins: __has_builtin, typed "
                                    "calls, -c and constant folding agree",
                           .run = run_consistency};
SuiteRegistration consistency_registration(&consistency_suite);

} // namespace

} // namespace vtest_suite
