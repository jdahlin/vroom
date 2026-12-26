/*
 * vtest --gen builtin-tests [--check] [--invalid-arity]: the shared integer
 * builtin tests with independently computed answers (src/test/vcc/generated_builtin_scalars.c;
 * vtest --gen builtin-tests before it).  The rows are the build's generated
 * frontend/integer-builtins.h.  Without --check it rewrites the file;
 * --check fails when the checked-in file differs.
 */
#include <array>
#include <bit>
#include <stdint.h>
#include <stdio.h>
#include "frontend/integer-builtins.h"
#include "source-check.h"

namespace vtest_check
{

namespace
{

using Row = frontend::IntegerBuiltin;
using Fold = frontend::IntegerFold;

/* a row's spelling without "__builtin_" */
const char *short_name(const Row &r)
{
    return r.name + strlen("__builtin_");
}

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

uint64_t answer(Fold fold, uint64_t value, int width, int count)
{
    uint64_t mask = mask_of(width);
    switch (fold) {
    case Fold::Bswap: {
        uint64_t r = 0;
        for (int i = 0; i < width / 8; i++)
            r = (r << 8) | ((value >> (8 * i)) & 0xff);
        return r;
    }
    case Fold::Bitreverse: {
        uint64_t r = 0;
        for (int i = 0; i < width; i++)
            r = (r << 1) | ((value >> i) & 1);
        return r;
    }
    case Fold::Popcount:
        return static_cast<uint64_t>(std::popcount(value));
    case Fold::Parity:
        return static_cast<uint64_t>(std::popcount(value) % 2);
    case Fold::Clz:
        return static_cast<uint64_t>(width - bit_length(value));
    case Fold::Ctz:
        return static_cast<uint64_t>(bit_length(value & (~value + 1)) - 1);
    case Fold::Clrsb: {
        uint64_t sign = value >> (width - 1);
        uint64_t magnitude = value;
        if (sign)
            magnitude = value ^ mask;
        return static_cast<uint64_t>(width - 1 - bit_length(magnitude));
    }
    case Fold::RotateLeft:
    case Fold::RotateRight: {
        int shift = count % width;
        if (fold == Fold::RotateRight)
            shift = (width - shift) % width;
        if (shift == 0)
            return value;
        return ((value << shift) | (value >> (width - shift))) & mask;
    }
    }
    fprintf(stderr, "unknown builtin fold %d\n", static_cast<int>(fold));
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
        if (!value && (r.fold == Fold::Clz || r.fold == Fold::Ctz))
            continue;
        uint64_t result = answer(r.fold, value, width, count);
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
                  short_name(r), arg, constant_count,
                  static_cast<unsigned long long>(result), short_name(r),
                  index);
        out.print("    volatile %s value_%zu = %s;", operand, index, arg);
        if (rotations)
            out.print("    volatile %s count_%zu = %d;", operand, index, count);
        out.print("    if (__builtin_%s(value_%zu%s) != 0x%llxull) return %zu;",
                  short_name(r), index, runtime_count,
                  static_cast<unsigned long long>(result), index + 1);
    }
}

int run_gen(Context &c)
{
    const auto &rows = frontend::integer_builtins;
    bool invalid_arity = false;
    for (int i = 0; i < std::ssize(c.files); i++) {
        if (!strcmp(c.files[i], "--invalid-arity"))
            invalid_arity = true;
    }
    if (invalid_arity) {
        for (const Row &r : rows) {
            size_t sig = strlen(r.signature);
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
                        short_name(r), count, short_name(r), args);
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
    for (const Row &r : rows) {
        out.print("static int test_%s(void)", short_name(r));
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
    int number = 0;
    for (const Row &r : rows)
        out.print("    if (test_%s()) return %d;", short_name(r), ++number);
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
