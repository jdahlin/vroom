/*
 * vtest --gen memory-cells [--check]: bounded portable memory regressions and independent u32
 * answers (src/test/vcc/generated_memory_cells.c; the Python generator before it).
 *
 * Fixed xorshift seed 0x6d656d35; no compiler or target output enters the oracle.  Six functions
 * keep the u32 struct private; six pass field addresses to a helper.  The operation interpreter
 * is separate from the C source emission.  --check verifies that the checked-in fixture matches.
 */
#include <array>
#include <stdint.h>
#include <stdio.h>
#include "source-check.h"

namespace vtest_check
{

namespace
{

constexpr uint32_t seed_value = 0x6d656d35;
constexpr std::array<uint32_t, 2> inputs = {0x12345678, 0xfffffedc};
constexpr int function_count = 12;
constexpr int operation_count = 32;

struct Operation {
    int kind = 0;
    uint32_t i = 0, j = 0, h = 0, b = 0;
    uint32_t n = 0;
    uint32_t shift = 0;
};

using Program = std::array<Operation, operation_count>;

struct Random {
    uint32_t seed = seed_value;
    uint32_t next()
    {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return seed;
    }
};

constexpr std::array<uint32_t, 3> union_patterns = {0x3f800001, 0x80000000,
                                                    0x41200000};

void operations(std::array<Program, function_count> *out)
{
    Random random;
    for (int function = 0; function < function_count; function++) {
        std::array<int, operation_count> kinds = {};
        for (int k = 0; k < 28; k++)
            kinds[static_cast<size_t>(k)] = k % 14;
        for (int k = 28; k < operation_count; k++)
            kinds[static_cast<size_t>(k)] =
                static_cast<int>(random.next() % 14);
        for (int k = operation_count - 1; k > 0; k--) {
            auto j = static_cast<size_t>(random.next() %
                                         static_cast<uint32_t>(k + 1));
            std::swap(kinds[static_cast<size_t>(k)], kinds[j]);
        }
        for (int index = 0; index < operation_count; index++) {
            int kind = kinds[static_cast<size_t>(index)];
            if (function < 6 && kind == 8)
                kind = 12;
            Operation &op = (*out)[static_cast<size_t>(function)]
                                  [static_cast<size_t>(index)];
            op.kind = kind;
            op.i = random.next() % 4;
            op.j = random.next() % 4;
            op.h = random.next() % 3;
            op.b = random.next() % 3;
            op.n = random.next();
            op.shift = random.next() % 31;
        }
    }
}

uint32_t model(const Program &ops, uint32_t x)
{
    std::array<uint32_t, 4> cells = {x, x + 17, x ^ 0xabcdef01u, x * 13};
    std::array<uint32_t, 3> halves = {65531, 17, x & 65535};
    std::array<uint32_t, 3> bytes = {249, 3, x & 255};
    uint32_t acc = 7;
    uint32_t union_bits = 0;
    for (const Operation &op : ops) {
        uint32_t &c = cells[op.i];
        uint32_t d = cells[op.j];
        switch (op.kind) {
        case 0:
            c = d + op.n;
            break;
        case 1:
            acc += c;
            break;
        case 2:
            c = op.n;
            c = cells[op.j] ^ (op.n >> 1);
            break;
        case 3:
            halves[op.h] = (d ^ op.n) & 65535;
            break;
        case 4:
            bytes[op.b] = (d + op.n) & 255;
            break;
        case 5:
            acc += halves[op.h] + bytes[op.b];
            break;
        case 6: {
            uint32_t old = c;
            c = d ^ (old + op.n);
            acc ^= old;
            break;
        }
        case 7:
            if (x & (1u << op.shift))
                c += op.n;
            else
                c ^= op.n;
            break;
        case 8: {
            uint32_t old = c;
            c = (old ^ op.n) + 7;
            acc += old;
            break;
        }
        case 9:
            union_bits = union_patterns[op.h];
            acc ^= union_bits;
            break;
        case 10:
            acc += c;
            break;
        case 11:
            acc ^= c + c;
            break;
        case 12:
            c += halves[op.h] + bytes[op.b];
            break;
        default:
            cells[op.j] = c + op.n;
            acc += c;
            break;
        }
    }
    for (size_t i = 0; i < cells.size(); i++)
        acc ^= cells[i] * static_cast<uint32_t>(i + 3);
    for (size_t i = 0; i < halves.size(); i++)
        acc += halves[i] * static_cast<uint32_t>(i + 11);
    for (size_t i = 0; i < bytes.size(); i++)
        acc ^= bytes[i] << (i * 8);
    return acc ^ union_bits;
}

void emit_operation(Context &out, const Operation &op)
{
    char *c = vtest_suite::text_format("cells.f%u", op.i);
    char *d = vtest_suite::text_format("cells.f%u", op.j);
    char *half = vtest_suite::text_format("halves[%u]", op.h);
    char *byte = vtest_suite::text_format("bytes[%u]", op.b);
    char *number = vtest_suite::text_format("0x%08xu", op.n);
    switch (op.kind) {
    case 0:
        out.print("    %s = %s + %s;", c, d, number);
        break;
    case 1:
        out.print("    acc += %s;", c);
        break;
    case 2:
        out.print("    %s = %s; %s = %s ^ (%s >> 1);", c, number, c, d, number);
        break;
    case 3:
        out.print("    %s = (unsigned short)(%s ^ %s);", half, d, number);
        break;
    case 4:
        out.print("    %s = (unsigned char)(%s + %s);", byte, d, number);
        break;
    case 5:
        out.print("    acc += %s + %s;", half, byte);
        break;
    case 6:
        out.print(
            "    temporary = %s; %s = %s ^ (temporary + %s); acc ^= temporary;",
            c, c, d, number);
        break;
    case 7:
        out.print("    if (x & (1u << %u)) %s += %s; else %s ^= %s;", op.shift,
                  c, number, c, number);
        break;
    case 8:
        out.print("    acc += memory_change(&%s, %s);", c, number);
        break;
    case 9:
        out.print("    bits.u = 0x%08xu; copy.f = bits.f; acc ^= copy.u;",
                  union_patterns[op.h]);
        break;
    case 10:
        out.print("    observable[0] = %s; temporary = observable[0]; "
                  "observable[1] = %s; acc "
                  "+= temporary;",
                  c, number);
        break;
    case 11:
        out.print("    acc ^= %s + %s;", c, c);
        break;
    case 12:
        out.print("    %s += %s + %s;", c, half, byte);
        break;
    default:
        out.print("    temporary = %s; temporary += %s; %s = temporary; "
                  "temporary ^= %s; acc += "
                  "%s;",
                  c, number, d, number, c);
        break;
    }
}

int run_memory_cells(Context &c)
{
    std::array<Program, function_count> functions = {};
    operations(&functions);
    Context out;
    out.print("/* Generated by vtest --gen memory-cells; seed 0x6d656d35.");
    out.print(
        " * The u32 interpreter supplies literal answers; no compiler oracle.");
    out.print(" * 12 functions x 32 bounded operation groups, two inputs per "
              "function.");
    out.print(" * Cases 0-5 use private scalar struct fields without array "
              "address decay;");
    out.print(" * cases 6-11 exercise helper escapes of fields from the same "
              "struct.");
    out.print(" * Union payloads are finite IEEE binary32 or negative zero; no "
              "FP math.");
    out.print(
        " * Volatile stores to observable[1] are deliberately unread; runtime");
    out.print(" * checks cannot prove their preservation "
              "(vcc-slot-observable.py does). */");
    out.print("_Static_assert(sizeof(unsigned) == 4 && sizeof(float) == 4, "
              "\"32-bit cells\");");
    out.print("#define NI __attribute__((noinline))");
    out.print("union word_bits { unsigned u; float f; };");
    out.print("struct four_cells { unsigned f0, f1, f2, f3; };");
    out.print("static volatile unsigned input;");
    out.print("static NI unsigned memory_change(unsigned *p, unsigned change)");
    out.print("{ unsigned previous = *p; *p = (previous ^ change) + 7u; return "
              "previous; }");
    out.print("");
    for (int index = 0; index < function_count; index++) {
        out.print("static NI unsigned memory_case_%d(unsigned x)", index);
        out.print("{");
        out.print("    struct four_cells cells;");
        out.print("    cells.f0 = x; cells.f1 = x + 17u;");
        out.print("    cells.f2 = x ^ 0xabcdef01u; cells.f3 = x * 13u;");
        out.print(
            "    unsigned short halves[3] = { 65531, 17, (unsigned short)x };");
        out.print("    unsigned char bytes[3] = { 249, 3, (unsigned char)x };");
        out.print("    volatile unsigned observable[2];");
        out.print("    union word_bits bits, copy = { .u = 0 };");
        out.print("    unsigned acc = 7, temporary;");
        for (const Operation &op : functions[static_cast<size_t>(index)])
            emit_operation(out, op);
        out.print("    acc ^= cells.f0 * 3u;");
        out.print("    acc ^= cells.f1 * 4u;");
        out.print("    acc ^= cells.f2 * 5u;");
        out.print("    acc ^= cells.f3 * 6u;");
        out.print("    for (unsigned i = 0; i < 3; ++i) acc += halves[i] * (i "
                  "+ 11u);");
        out.print("    for (unsigned i = 0; i < 3; ++i) acc ^= "
                  "(unsigned)bytes[i] << (i * 8u);");
        out.print("    return acc ^ copy.u;");
        out.print("}");
        out.print("");
    }
    out.print("int main(void)");
    out.print("{");
    for (int index = 0; index < function_count; index++) {
        for (size_t sample = 0; sample < inputs.size(); sample++) {
            uint32_t x = inputs[sample];
            out.print("    input = 0x%08xu;", x);
            out.print("    if (memory_case_%d(input) != 0x%08xu) return %zu;",
                      index, model(functions[static_cast<size_t>(index)], x),
                      static_cast<size_t>(index) * 2 + sample + 1);
        }
    }
    out.print("    return 0;");
    out.print("}");
    char *target = c.path("src/test/vcc/generated_memory_cells.c");
    if (c.check) {
        size_t length = 0;
        char *current = vtest_suite::file_text(target, &length);
        if (!current || length != out.out_size ||
            memcmp(current, out.out, length)) {
            c.print("generated_memory_cells.c differs; rerun vtest --gen "
                    "memory-cells");
            return 1;
        }
    } else {
        FILE *f = fopen(target, "w");
        if (!f)
            return 2;
        fwrite(out.out, 1, out.out_size, f);
        fclose(f);
    }
    c.print("generated memory cells: 12 functions, 384 operation groups, 24 "
            "literal checks");
    return 0;
}

Check gen_memory_cells = {
    .name = "gen-memory-cells",
    .about = "generated_memory_cells.c: bounded memory regressions",
    .run = run_memory_cells,
    .in_all = false};
CheckRegistration gen_memory_cells_registration(&gen_memory_cells);

} // namespace

} // namespace vtest_check
