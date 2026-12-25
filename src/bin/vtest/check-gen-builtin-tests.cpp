/*
 * vtest --gen builtin-tests [--check] [--invalid-arity] [--registry FILE]: the shared integer
 * builtin tests with independently computed answers (src/test/vcc/generated_builtin_scalars.c;
 * vtest --gen builtin-tests before it).  The rows come from the build's
 * generated/include/frontend/integer-builtins.inc.  Without --check it rewrites the file;
 * --check fails when the checked-in file differs.
 */
#include <array>
#include <bit>
#include <stdint.h>
#include <stdio.h>
#include "source-check.h"

namespace vtest_check
{

namespace
{

struct Row {
    char *name = nullptr;
    char *signature = nullptr;
    char *family = nullptr;
};

struct TypeInfo {
    char code;
    const char *type;
    int width; /* 0: the target's long */
};

constexpr std::array<TypeInfo, 8> types = {{
    {.code = 'C', .type = "unsigned char", .width = 8},
    {.code = 'h', .type = "unsigned short", .width = 16},
    {.code = 'u', .type = "unsigned int", .width = 32},
    {.code = 'i', .type = "int", .width = 32},
    {.code = 'L', .type = "unsigned long", .width = 0},
    {.code = 'l', .type = "long", .width = 0},
    {.code = 'W', .type = "unsigned long long", .width = 64},
    {.code = 'w', .type = "long long", .width = 64},
}};

const TypeInfo &type_of(char code)
{
    for (const TypeInfo &t : types)
        if (t.code == code)
            return t;
    return types[0];
}

uint64_t mask_of(int width)
{
    if (width == 64)
        return ~uint64_t{0};
    return (uint64_t{1} << width) - 1;
}

int bit_length(uint64_t v)
{
    return 64 - std::countl_zero(v);
}

uint64_t answer(const char *family, uint64_t value, int width, int count)
{
    uint64_t mask = mask_of(width);
    if (!strcmp(family, "bswap")) {
        uint64_t r = 0;
        for (int i = 0; i < width / 8; i++)
            r = (r << 8) | ((value >> (8 * i)) & 0xff);
        return r;
    }
    if (!strcmp(family, "bitreverse")) {
        uint64_t r = 0;
        for (int i = 0; i < width; i++)
            r = (r << 1) | ((value >> i) & 1);
        return r;
    }
    if (!strcmp(family, "popcount"))
        return static_cast<uint64_t>(std::popcount(value));
    if (!strcmp(family, "parity"))
        return static_cast<uint64_t>(std::popcount(value) % 2);
    if (!strcmp(family, "clz"))
        return static_cast<uint64_t>(width - bit_length(value));
    if (!strcmp(family, "ctz"))
        return static_cast<uint64_t>(bit_length(value & (~value + 1)) - 1);
    if (!strcmp(family, "clrsb")) {
        uint64_t sign = value >> (width - 1);
        uint64_t magnitude = value;
        if (sign)
            magnitude = value ^ mask;
        return static_cast<uint64_t>(width - 1 - bit_length(magnitude));
    }
    if (!strcmp(family, "rotate_left") || !strcmp(family, "rotate_right")) {
        int shift = count % width;
        if (!strcmp(family, "rotate_right"))
            shift = (width - shift) % width;
        if (shift == 0)
            return value;
        return ((value << shift) | (value >> (width - shift))) & mask;
    }
    fprintf(stderr, "unknown builtin family %s\n", family);
    exit(1);
}

void test_cases(Context &out, const Row &r, int width)
{
    const char *operand = type_of(r.signature[1]).type;
    bool rotations = strlen(r.signature) == 3;
    uint64_t mask = mask_of(width);
    std::array<uint64_t, 5> values = {0, 1, uint64_t{1} << (width - 1), mask,
                                      0x8912345678abcdefull & mask};
    std::array<int, 5> counts = {0, width, width + 1, width - 1, 3};
    for (size_t index = 0; index < values.size(); index++) {
        uint64_t value = values[index];
        int count = counts[index];
        if (!value && (!strcmp(r.family, "clz") || !strcmp(r.family, "ctz")))
            continue;
        uint64_t result = answer(r.family, value, width, count);
        char *arg = vtest_suite::text_format(
            "(%s)0x%llxull", operand, static_cast<unsigned long long>(value));
        char *constant_count = vtest_suite::text_dup("");
        char *runtime_count = vtest_suite::text_dup("");
        if (rotations) {
            constant_count =
                vtest_suite::text_format(", (%s)%d", operand, count);
            runtime_count = vtest_suite::text_format(", count_%zu", index);
        }
        out.print("    STATIC_ASSERT(__builtin_%s(%s%s) == 0x%llxull, \"%s "
                  "constant case %zu\");",
                  r.name, arg, constant_count,
                  static_cast<unsigned long long>(result), r.name, index);
        out.print("    volatile %s value_%zu = %s;", operand, index, arg);
        if (rotations)
            out.print("    volatile %s count_%zu = %d;", operand, index, count);
        out.print("    if (__builtin_%s(value_%zu%s) != 0x%llxull) return %zu;",
                  r.name, index, runtime_count,
                  static_cast<unsigned long long>(result), index + 1);
    }
}

/* INTEGER_BUILTIN("__builtin_NAME", CcBuiltinX, 0|1, "SIG", Family) rows */
bool registry_rows(const char *path, common::vector<Row> *rows)
{
    size_t length = 0;
    char *text = vtest_suite::file_text(path, &length);
    if (!text)
        return false;
    for (char *rest = text, *line = nullptr; (line = strsep(&rest, "\n"));) {
        if (strncmp(line, "INTEGER_BUILTIN", 15))
            continue;
        char *name = strstr(line, "(\"__builtin_");
        char *sig = nullptr;
        char *family = nullptr;
        if (name) {
            name += 12;
            char *quote = strchr(name, '"');
            char *comma = strstr(name, ", \"");
            char *fam = nullptr;
            if (quote && comma) {
                /* the signature is the last quoted word */
                sig = comma + 3;
                char *sig_end = strchr(sig, '"');
                if (sig_end && !strncmp(sig_end, "\", ", 3)) {
                    *sig_end = 0;
                    fam = sig_end + 3;
                    char *close = strchr(fam, ')');
                    if (close) {
                        *close = 0;
                        family = fam;
                    }
                }
                *quote = 0;
            }
        }
        if (!family || !sig) {
            fprintf(stderr, "invalid builtin registry row: %s\n", line);
            return false;
        }
        Row &r = rows->emplace_back();
        r.name = vtest_suite::text_dup(name);
        r.signature = vtest_suite::text_dup(sig);
        /* CamelCase to snake_case */
        char *snake = static_cast<char *>(malloc(strlen(family) * 2 + 1));
        size_t n = 0;
        for (size_t i = 0; family[i]; i++) {
            char ch = family[i];
            if (ch >= 'A' && ch <= 'Z') {
                if (i > 0)
                    snake[n++] = '_';
                ch = static_cast<char>(ch - 'A' + 'a');
            }
            snake[n++] = ch;
        }
        snake[n] = 0;
        r.family = snake;
    }
    return true;
}

int run_gen(Context &c)
{
    const char *registry_arg = nullptr;
    bool invalid_arity = false;
    for (int i = 0; i < std::ssize(c.files); i++) {
        if (!strcmp(c.files[i], "--invalid-arity"))
            invalid_arity = true;
        else if (!strcmp(c.files[i], "--registry") &&
                 i + 1 < std::ssize(c.files))
            registry_arg = c.files[++i];
    }
    char *registry = nullptr;
    if (registry_arg)
        registry = vtest_suite::text_dup(registry_arg);
    else
        registry = c.path(
            "build/linux/src/generated/include/frontend/integer-builtins.inc");
    common::vector<Row> rows;
    if (!registry_rows(registry, &rows)) {
        c.print("gen builtin-tests: cannot read %s", registry);
        return 1;
    }
    if (invalid_arity) {
        for (int i = 0; i < std::ssize(rows); i++) {
            size_t sig = strlen(rows[i].signature);
            std::array<size_t, 2> arities = {sig - 2, sig};
            for (size_t count : arities) {
                char *args = vtest_suite::text_dup("");
                for (size_t k = 0; k < count; k++) {
                    const char *separator = ", ";
                    if (k == 0)
                        separator = "";
                    args = vtest_suite::text_format("%s%s1", args, separator);
                }
                c.print("void bad_%s_%zu(void) { (void)__builtin_%s(%s); }",
                        rows[i].name, count, rows[i].name, args);
            }
        }
        return 0;
    }
    Context out;
    out.print("/* Generated by vtest --gen builtin-tests. */");
    out.print("");
    out.print("#ifdef __cplusplus");
    out.print("#define STATIC_ASSERT static_assert");
    out.print("#else");
    out.print("#define STATIC_ASSERT _Static_assert");
    out.print(
        "#if defined(__aarch64__) && __has_builtin(__builtin_ia32_crc32qi)");
    out.print("#error x86 builtin advertised on arm64");
    out.print("#endif");
    out.print("#if defined(__x86_64__) && __has_builtin(__builtin_arm_dmb)");
    out.print("#error arm builtin advertised on x86-64");
    out.print("#endif");
    out.print("#endif");
    out.print("");
    for (int i = 0; i < std::ssize(rows); i++) {
        const Row &r = rows[i];
        out.print("static int test_%s(void)", r.name);
        out.print("{");
        int width = type_of(r.signature[1]).width;
        if (width == 0) {
            out.print("#if __SIZEOF_LONG__ == 8");
            test_cases(out, r, 64);
            out.print("#else");
            test_cases(out, r, 32);
            out.print("#endif");
        } else {
            test_cases(out, r, width);
        }
        out.print("    return 0;");
        out.print("}");
        out.print("");
    }
    out.print("#undef STATIC_ASSERT");
    out.print("");
    out.print("int main(void)");
    out.print("{");
    for (int i = 0; i < std::ssize(rows); i++)
        out.print("    if (test_%s()) return %d;", rows[i].name, i + 1);
    out.print("    return 0;");
    out.print("}");
    char *target = c.path("src/test/vcc/generated_builtin_scalars.c");
    if (c.check) {
        size_t length = 0;
        char *current = vtest_suite::file_text(target, &length);
        if (!current || length != out.out.n ||
            memcmp(current, out.out.p, length)) {
            c.print("Run vtest --gen builtin-tests to refresh builtin tests");
            return 1;
        }
        return 0;
    }
    FILE *f = fopen(target, "w");
    if (!f)
        return 2;
    fwrite(out.out.p, 1, out.out.n, f);
    fclose(f);
    return 0;
}

Check gen_builtin_tests = {
    .name = "gen-builtin-tests",
    .about = "generated_builtin_scalars.c from the integer builtin registry",
    .run = run_gen,
    .in_all = false};
CheckRegistration gen_builtin_tests_registration(&gen_builtin_tests);

} // namespace

} // namespace vtest_check
