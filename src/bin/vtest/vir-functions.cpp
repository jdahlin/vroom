/*
 * Random functions in VIR's text form (vir-functions.h): integers, floats and vectors, memory of the frame and outside it,
 * branches that meet again, switches, and loops, some of them over arrays.
 *
 * A computation is a line of `computations`: steps separated by `|`, each `TYPE:instruction`, whose last is a new value.
 * A type is one letter (types below).  In an instruction %t is a value of type t at hand or a constant, ~1 and ~2 are the
 * first and second of these again, @1 and @2 are the results of the first and second step, and #n a number below n.
 */
#include "vir-functions.h"
#include "random.h"
#include <algorithm>
#include <array>
#include <bit>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

constexpr size_t SLOT_BYTES = 128;
constexpr size_t SLOTS = 3;
constexpr size_t LOCALS = 3; /* slots behind them of one value each */
constexpr size_t TYPES = 9;

struct Type {
    char letter = 0;
    const char *name = "";
    size_t lane = 0, size = 0; /* bytes */
};
constexpr std::array<Type, TYPES + 1> types = {{
    {.letter = 'i', .name = "i32", .lane = 4, .size = 4},
    {.letter = 'l', .name = "i64", .lane = 8, .size = 8},
    {.letter = 'f', .name = "f32", .lane = 4, .size = 4},
    {.letter = 'd', .name = "f64", .lane = 8, .size = 8},
    {.letter = 'I', .name = "i32x4", .lane = 4, .size = 16},
    {.letter = 'L', .name = "i64x2", .lane = 8, .size = 16},
    {.letter = 'F', .name = "f32x4", .lane = 4, .size = 16},
    {.letter = 'D', .name = "f64x2", .lane = 8, .size = 16},
    {.letter = 'H', .name = "i16x8", .lane = 2, .size = 16},
    /* (made in a computation only: no value at hand) */
    {.letter = 'p', .name = "ptr", .lane = 8, .size = 8},
}};
constexpr size_t I32 = 0, I64 = 1;

size_t type_of(char letter)
{
    size_t type = 0;
    while (type < TYPES && types[type].letter != letter)
        type++;
    return type;
}

constexpr std::array integer_computations = {
    "i:add %i, %i",
    "i:sub %i, %i",
    "i:mul %i, %i",
    "i:and %i, %i",
    "i:or %i, %i",
    "i:xor %i, %i",
    "i:shl %i, #32",
    "i:lshr %i, #32",
    "i:ashr %i, #32",
    "i:neg %i",
    "i:not %i",
    "i:clz %i",
    "i:ctz %i",
    "i:bswap %i",
    "i:popcnt %i",
    "i:trunc %l",
    "i:ext.1s %i",
    "i:ext.1u %i",
    "i:ext.2s %i",
    "i:ext.2u %i",
    "l:ext.4s %i",
    "l:ext.4u %i",
    "l:ext.1u %i",
    "l:ext.2s %i",
    "l:add %l, %l",
    "l:sub %l, %l",
    "l:mul %l, %l",
    "l:and %l, %l",
    "l:or %l, %l",
    "l:xor %l, %l",
    "l:shl %l, #64",
    "l:lshr %l, #64",
    "l:ashr %l, #64",
    "l:neg %l",
    "l:not %l",
    "l:clz %l",
    "l:ctz %l",
    "l:bswap %l",
    "l:umulhi %l, %l",
    "l:smulhi %l, %l",
    /* a comparison and what is made of one */
    "i:icmp.eq %i, %i",
    "i:icmp.ne %i, %i",
    "i:icmp.slt %i, %i",
    "i:icmp.ule %i, %i",
    "i:icmp.sgt %l, %l",
    "i:icmp.uge %l, %l",
    "i:icmp.ult %l, %l",
    "i:icmp.slt %i, %i|i:select @1, ~1, ~2",
    "i:icmp.ugt %i, %i|i:select @1, ~1, %i",
    "l:select %i, %l, %l",
    "i:icmp.eq %l, 0|l:select @1, %l, ~1",
    "i:icmp.slt %i, 0|i:icmp.ne @1, 0|i:xor @2, 1",
    /* a sum that goes on with a term or without it */
    "i:or %i, %i|i:or @1, %i|i:select %i, @2, @1",
    "l:sub %l, %l|l:sub @1, %l|l:select %i, @1, @2",
    /* divisions that cannot fail */
    "i:udiv %i, 7",
    "i:sdiv %i, 10",
    "i:srem %i, 8",
    "i:urem %i, 12",
    "l:udiv %l, 1000",
    "l:sdiv %l, 16",
    "l:srem %l, 60",
    "i:or %i, 1|i:udiv %i, @1",
    "l:or %l, 1|l:urem %l, @1",
    /* no signed overflow */
    "l:ext.4s %i|l:add @1, #100 nsw",
    "l:ext.4s %i|l:mul @1, 12 nsw",
    "i:and %i, 1023|i:sub @1, #100 nsw",
    "i:and %i, 255|i:shl @1, 3 nsw nuw|l:ext.4s @2",
    "i:and %i, 255|i:add @1, #16 nsw nuw|l:ext.4u @2",
    /* a rotation, a carry, both halves of a product, a sum with a common factor */
    "i:shl %i, 5|i:lshr ~1, 27|i:or @1, @2",
    "l:shl %l, 40|l:lshr ~1, 24|l:or @1, @2",
    "l:add %l, %l|i:icmp.ult @1, ~1|l:ext.4u @2",
    "l:sub %l, %l|i:icmp.ult ~1, ~2|l:ext.4u @2",
    /* numbers of two words: the sums, or the differences, before the carries */
    "l:add %l, %l|l:add @1, %l|i:icmp.ult @1, ~1|l:ext.4u @3|l:add @2, @4",
    "l:add %l, %l|l:add @1, %l|i:icmp.ult @1, ~2|i:icmp.ult @2, @1|i:add @3, "
    "@4",
    "l:sub %l, %l|l:sub @1, %l|i:icmp.ult ~1, ~2|l:ext.4u @3|l:sub @2, @4",
    "l:mul %l, %l|l:umulhi ~1, ~2|l:xor @1, @2",
    "l:mul %l, %l|l:mul ~1, %l|l:add @1, @2",
    "l:and %l, 255|l:shl %l, 8|l:or @1, @2",
    /* is the pointer null, which may have been read through */
    "i:icmp.ne v0, 0",
    "p:ptradd v1, 16|i:icmp.eq @1, 0",
};

constexpr std::array float_computations = {
    "f:fadd %f, %f",
    "f:fsub %f, %f",
    "f:fmul %f, %f",
    "f:fdiv %f, %f",
    "f:fneg %f",
    "f:fabs %f",
    "d:fadd %d, %d",
    "d:fsub %d, %d",
    "d:fmul %d, %d",
    "d:fdiv %d, %d",
    "d:fneg %d",
    "d:fsqrt %d",
    "d:fext %f",
    "f:ftrunc %d",
    "d:s2f %i",
    "d:s2f %l",
    "f:u2f %i",
    "f:s2f %i",
    "l:bitcast %d",
    "i:bitcast %f",
    "d:bitcast %l",
    "f:bitcast %i",
    "i:fcmp.olt %d, %d",
    "i:fcmp.une %f, %f",
    "i:fcmp.oeq %d, %d",
    "i:fcmp.uno %f, %f",
    "d:select %i, %d, %d",
    "f:select %i, %f, %f",
    "i:fcmp.olt %d, %d|d:select @1, ~1, ~2",
    "i:fcmp.ogt %f, %f|f:select @1, ~1, ~2",
    "i:fcmp.olt %d, %d|d:select @1, ~2, ~1",
    "d:s2f %i|i:f2s @1",
    "d:call @fabs %%dd (%d)",
    "d:call @sqrt %%dd (%d)",
    "d:call @fmin %%ddd (%d, %d)",
};

constexpr std::array vector_computations = {
    "I:add %I, %I",
    "I:sub %I, %I",
    "I:mul %I, %I",
    "I:and %I, %I",
    "I:xor %I, %I",
    "I:shl %I, #32:i32",
    "I:lshr %I, #32:i32",
    "I:ashr %I, #32:i32",
    "I:vsplat 0:i32|I:ashr @1, #32:i32",
    "I:not %I",
    "I:neg %I",
    "I:vsplat %i",
    "I:vseries",
    "I:vrev %I",
    "I:vicmp.sgt %I, %I",
    "I:vicmp.eq %I, %I|I:vbitsel @1, %I, ~1",
    "I:vinsert %I, %i, #4",
    "i:vextract %I, #4",
    "i:vreduce %I",
    "I:bitcast %L",
    "L:add %L, %L",
    "L:sub %L, %L",
    "L:or %L, %L",
    "L:vsplat %l",
    "L:vsplat %l|L:vinsert @1, %l, 1",
    "L:vicmp.ult %L, %L",
    "l:vextract %L, #2",
    "l:vreduce %L",
    "L:bitcast %D",
    "F:fadd %F, %F",
    "F:fsub %F, %F",
    "F:fmul %F, %F",
    "F:fneg %F",
    "F:vsplat %f",
    "F:vsplat %f|F:vinsert @1, %f, 1|F:vinsert @2, %f, 2",
    "F:vinsert %F, %f, #4",
    "f:vextract %F, #4",
    "f:vextract %F, 1|F:vinsert %F, @1, 2",
    "I:vfcmp.olt %F, %F|F:vbitsel @1, ~1, ~2",
    "F:vs2f %I",
    "F:bitcast %I",
    "D:fadd %D, %D",
    "D:fmul %D, %D",
    "D:fdiv %D, %D",
    "D:vsplat %d",
    "D:vsplat %d|D:vinsert @1, %d, 1",
    "d:vextract %D, #2",
    "d:vextract %D, 1|d:vextract %D, 0|D:vsplat @1",
    "D:bitcast %L",
    "H:add %H, %H",
    "H:sub %H, %H",
    "H:and %H, %H",
    "H:lshr %H, #16:i32",
    "H:umulhi %H, %H",
    "H:vsplat 7:i32|H:udiv %H, @1",
    "H:vsplat 640:i32|H:udiv %H, @1",
    "H:vsplat %i",
    "H:vicmp.ult %H, %H",
    "I:bitcast %H",
    "H:bitcast %I",
};

/* what an array loop makes of the element it has loaded, ~1, and stores */
struct ElementWork {
    char type = 0;
    const char *access = "";
    size_t size = 0;
    const char *work = "";
    const char *sum = ""; /* of the round's value @1 and the sum so far */
};
constexpr std::array<ElementWork, 14> element_works = {{
    {.type = 'i',
     .access = "4u",
     .size = 4,
     .work = "i:add ~1, %i",
     .sum = "add"},
    {.type = 'i',
     .access = "4u",
     .size = 4,
     .work = "i:mul ~1, 3|i:xor @1, %i",
     .sum = "add"},
    {.type = 'i',
     .access = "4u",
     .size = 4,
     .work = "i:shl ~1, 5",
     .sum = "xor"},
    {.type = 'i',
     .access = "4u",
     .size = 4,
     .work = "i:icmp.slt ~1, 0|i:select @1, 0, ~1",
     .sum = "or"},
    {.type = 'i',
     .access = "4u",
     .size = 4,
     .work = "i:sub %i, ~1",
     .sum = "add"},
    {.type = 'i',
     .access = "1u",
     .size = 1,
     .work = "i:xor ~1, 85",
     .sum = "add"},
    {.type = 'i',
     .access = "1u",
     .size = 1,
     .work = "i:add ~1, 1",
     .sum = "or"},
    {.type = 'i',
     .access = "2u",
     .size = 2,
     .work = "i:add ~1, %i",
     .sum = "add"},
    {.type = 'i',
     .access = "2u",
     .size = 2,
     .work = "i:lshr ~1, 3",
     .sum = "add"},
    {.type = 'l',
     .access = "8u",
     .size = 8,
     .work = "l:add ~1, %l",
     .sum = "add"},
    {.type = 'l',
     .access = "8u",
     .size = 8,
     .work = "l:xor ~1, %l",
     .sum = "add"},
    {.type = 'f',
     .access = "4",
     .size = 4,
     .work = "f:fmul ~1, %f|f:fadd @1, 0x1p+0",
     .sum = "fadd"},
    {.type = 'd',
     .access = "8",
     .size = 8,
     .work = "d:fadd ~1, %d",
     .sum = "fadd"},
    {.type = 'd',
     .access = "8",
     .size = 8,
     .work = "d:fmul ~1, ~1",
     .sum = "fadd"},
}};

/* the values at hand of each type: those of the blocks on the way here */
struct Values {
    std::array<std::array<int, 24>, TYPES> value = {};
    std::array<size_t, TYPES> count = {};

    void add(size_t type, int v)
    {
        if (count[type] < value[type].size())
            value[type][count[type]++] = v;
        else /* (the oldest but the parameters' goes) */
            value[type][2 + static_cast<size_t>(v) % 22] = v;
    }
};

/* what an instruction names: a value or a constant */
using Operand = std::array<char, 40>;

struct Writer {
    FILE *out = nullptr;
    Random random = {};
    int next_value = 0, next_block = 1;
    int budget = 0; /* statements left */
    bool vectors = false, floats = false;
    /* a tail call of the function to itself: no address of its frame goes anywhere (tail-recursion asks that), so its
       bases are the two pointers */
    bool calls_itself = false;
    bool dispatches = false; /* it has its one computed goto */
    std::array<size_t, LOCALS> local_type = {};

    bool chance(size_t percent)
    {
        return random.below(100) < percent;
    }
    int block_make()
    {
        return next_block++;
    }
    size_t type_any()
    {
        if (vectors && chance(40))
            return 4 + random.below(5);
        if (floats && chance(40))
            return 2 + random.below(2);
        return random.below(2);
    }

    Operand constant(size_t type)
    {
        constexpr std::array<const char *, 14> integers = {
            "0",  "1",   "-1",  "2",     "3",          "4",  "7",
            "16", "255", "100", "65535", "2147483647", "-8", "31"};
        constexpr std::array<const char *, 6> floating = {
            "0x0p+0", "-0x0p+0", "0x1p+0", "0x1.8p+1", "-0x1p-2", "0x1p+10"};
        Operand text = {};
        const char *number = integers[random.below(integers.size())];
        if (types[type].letter == 'f' || types[type].letter == 'd')
            number = floating[random.below(floating.size())];
        snprintf(text.data(), text.size(), "%s:%s", number, types[type].name);
        return text;
    }
    Operand value_named(int v)
    {
        Operand text = {};
        snprintf(text.data(), text.size(), "v%d", v);
        return text;
    }
    Operand operand(size_t type, const Values &values)
    {
        if (types[type].size < 16 && chance(20))
            return constant(type);
        /* (the newest most often: chains of operations are what passes look for) */
        size_t at = random.below(values.count[type]);
        if (chance(50))
            at = std::max(at, random.below(values.count[type]));
        return value_named(values.value[type][at]);
    }

    /* a computation's steps, the operands ~1 and ~2 given or picked; its last value */
    int compute(const char *steps, const Values &values, const char *first = "")
    {
        std::array<Operand, 6> picked = {};
        std::array<int, 6> made = {};
        size_t picks = 0, count = 0;
        if (*first)
            snprintf(picked[picks++].data(), picked[0].size(), "%s", first);
        for (const char *at = steps; *at;) {
            const size_t type = type_of(*at);
            made[count] = next_value++;
            fprintf(out, "  v%d:%s = ", made[count], types[type].name);
            for (at += 2; *at && *at != '|'; at++) {
                if (*at == '%' && at[1] == '%') {
                    putc(*++at, out);
                } else if (*at == '%') {
                    const Operand text = operand(type_of(*++at), values);
                    fputs(text.data(), out);
                    if (picks < picked.size())
                        picked[picks++] = text;
                } else if (*at == '~') {
                    fputs(picked[static_cast<size_t>(*++at - '1')].data(), out);
                } else if (*at == '@' && at[1] >= '1' && at[1] <= '9') {
                    fprintf(out, "v%d", made[static_cast<size_t>(*++at - '1')]);
                } else if (*at == '#') {
                    char *end = nullptr;
                    fprintf(out, "%zu",
                            random.below(strtoul(at + 1, &end, 10)));
                    at = end - 1;
                } else {
                    putc(*at, out);
                }
            }
            putc('\n', out);
            count++;
            if (*at)
                at++;
        }
        return made[count - 1];
    }
    void computation(Values *values)
    {
        const char *steps =
            integer_computations[random.below(integer_computations.size())];
        if (vectors && chance(45))
            steps =
                vector_computations[random.below(vector_computations.size())];
        else if (floats && chance(45))
            steps = float_computations[random.below(float_computations.size())];
        const char *last = steps;
        if (const char *bar = strrchr(steps, '|'))
            last = bar + 1;
        values->add(type_of(*last), compute(steps, *values));
    }

    /* a slot, or one of the two pointers the function is given */
    /* one of the slots, or behind them one of the two pointers */
    size_t base_number()
    {
        if (calls_itself)
            return SLOTS + random.below(2);
        return random.below(SLOTS + 2);
    }
    Operand base_any()
    {
        Operand text = {};
        const size_t base = base_number();
        if (base < SLOTS)
            snprintf(text.data(), text.size(), "$%zu", base);
        else
            snprintf(text.data(), text.size(), "v%zu", base - SLOTS);
        return text;
    }
    /* the address of `size` bytes in one of the bases' 128 */
    Operand address(size_t size, const Values &values)
    {
        const Operand base = base_any();
        Operand text = base;
        size_t offset = size * random.below(SLOT_BYTES / 2 / size);
        if (chance(60)) /* (most of them close together, so that they meet) */
            offset = size * random.below(std::max<size_t>(16 / size, 1));
        if (size < 16 && chance(8)) /* (across two of its places) */
            offset += 1 + random.below(size);
        if (chance(30)) {
            /* (a masked index, scaled) */
            const Operand index = operand(I64, values);
            fprintf(out,
                    "  v%d:i64 = and %s, 3:i64\n  v%d:i64 = mul v%d, %zu:i64\n",
                    next_value, index.data(), next_value + 1, next_value, size);
            next_value += 2;
            fprintf(out, "  v%d:ptr = ptradd %s, v%d\n", next_value,
                    base.data(), next_value - 1);
            text = value_named(next_value++);
        }
        if (offset && text[0] == '$') {
            const size_t length = strlen(text.data());
            snprintf(text.data() + length, text.size() - length, "+%zu",
                     offset);
        } else if (offset) {
            fprintf(out, "  v%d:ptr = ptradd %s, %zu:i64\n", next_value,
                    text.data(), offset);
            text = value_named(next_value++);
        }
        if (chance(10))
            text = integer_address(text);
        return text;
    }
    /* the same address by way of an integer, as a tagged pointer's field */
    Operand integer_address(const Operand &pointer)
    {
        const size_t tag = 1 + random.below(16);
        fprintf(out,
                "  v%d:ptr = ptradd %s, %zu:i64\n  v%d:i64 = p2i v%d\n"
                "  v%d:i64 = sub v%d, %zu:i64\n  v%d:ptr = i2p v%d\n",
                next_value, pointer.data(), tag, next_value + 1, next_value,
                next_value + 2, next_value + 1, tag, next_value + 3,
                next_value + 2);
        next_value += 4;
        return value_named(next_value - 1);
    }
    void load(Values *values)
    {
        const size_t type = type_any();
        size_t width = types[type].lane;
        const char *sign = "";
        if (type <= I64) {
            sign = "u";
            if (chance(40))
                width = size_t{1} << random.below(3);
            if (width < types[type].size && chance(50))
                sign = "s";
        }
        const Operand from =
            address(std::max(width, types[type].size * (type > I64)), *values);
        fprintf(out, "  v%d:%s = load.%zu%s %s\n", next_value, types[type].name,
                width, sign, from.data());
        values->add(type, next_value++);
    }
    void store(const Values &values)
    {
        const size_t type = type_any();
        size_t width = types[type].lane;
        if (type <= I64 && chance(30))
            width = size_t{1} << random.below(3);
        const Operand to =
            address(std::max(width, types[type].size * (type > I64)), values);
        const Operand value = operand(type, values);
        fprintf(out, "  store.%zu %s, %s\n", width, to.data(), value.data());
    }
    /* stores side by side, of constants, of lanes or of anything, sometimes read as one */
    void stores_beside(Values *values)
    {
        size_t type = random.below(4);
        if (chance(20)) /* (of a vector: 32 bytes) */
            type = 4 + random.below(4);
        const size_t size = types[type].size;
        const size_t count = 2 + random.below(16 / size);
        const size_t slot = base_number();
        const size_t offset = 16 * random.below(SLOT_BYTES / 16 - 2);
        const bool constants = chance(40), same = chance(30);
        const Operand one = operand(type, *values);
        for (size_t k = 0; k < count; k++) {
            Operand value = operand(type, *values);
            if (constants && size < 16)
                value = constant(type);
            if (same)
                value = one;
            if (slot < SLOTS) {
                fprintf(out, "  store.%zu $%zu+%zu, %s\n", types[type].lane,
                        slot, offset + k * size, value.data());
                continue;
            }
            fprintf(out,
                    "  v%d:ptr = ptradd v%zu, %zu:i64\n  store.%zu v%d, %s\n",
                    next_value, slot - SLOTS, offset + k * size,
                    types[type].lane, next_value, value.data());
            next_value++;
        }
        if (slot < SLOTS && chance(50)) {
            fprintf(out, "  v%d:i64x2 = load.8 $%zu+%zu\n", next_value, slot,
                    offset);
            values->add(5, next_value++);
        }
    }
    /* a slot of one value, as a variable of the source is: always read and written as its type */
    void local_access(Values *values)
    {
        const size_t local = random.below(LOCALS), type = local_type[local];
        const char *sign = "";
        if (type <= I64)
            sign = "u";
        if (chance(50)) {
            const Operand value = operand(type, *values);
            fprintf(out, "  store.%zu $%zu, %s\n", types[type].lane,
                    SLOTS + local, value.data());
            return;
        }
        fprintf(out, "  v%d:%s = load.%zu%s $%zu\n", next_value,
                types[type].name, types[type].lane, sign, SLOTS + local);
        values->add(type, next_value++);
    }
    /* one of the C library's, or its checked form: of a size that is known or not, a move within one slot
       often */
    void library_call(size_t from, size_t to, const Values &values)
    {
        constexpr std::array<const char *, 3> names = {"memcpy", "memmove",
                                                       "memset"};
        const size_t which = random.below(names.size());
        const bool is_checked = chance(40);
        Operand size = {}, second = {}, room = {};

        snprintf(size.data(), size.size(), "%zu:i64", random.below(40));
        if (chance(20)) {
            const Operand bytes = operand(I64, values);
            fprintf(out, "  v%d:i64 = and %s, 31:i64\n", next_value,
                    bytes.data());
            size = value_named(next_value++);
        }
        if (which == 1 && chance(70))
            to = from;
        if (which == 2)
            second = chance(50) ? Operand{"0:i64"} : operand(I64, values);
        else
            snprintf(second.data(), second.size(), "$%zu+%zu", from,
                     random.below(40));
        if (is_checked)
            snprintf(room.data(), room.size(), ", %s:i64",
                     chance(50) ? "-1" : "64");
        fprintf(out, "  v%d:ptr = call @%s%s%s %%%s ($%zu+%zu, %s, %s%s)\n",
                next_value++, is_checked ? "__" : "", names[which],
                is_checked ? "_chk" : "", is_checked ? "chk" : "mem", to,
                random.below(40), second.data(), size.data(), room.data());
    }
    void copy(const Values &values)
    {
        constexpr std::array<size_t, 6> sizes = {4, 8, 12, 16, 32, 64};
        if (calls_itself)
            return;
        const size_t from = random.below(SLOTS),
                     size = sizes[random.below(sizes.size())];
        const size_t to = (from + 1 + random.below(SLOTS - 1)) % SLOTS;
        if (chance(40)) {
            library_call(from, to, values);
        } else if (chance(30)) {
            const Operand byte = operand(I32, values);
            fprintf(out, "  memset $%zu, %s, %zu:i64\n", to, byte.data(), size);
        } else {
            fprintf(out, "  memcpy $%zu, $%zu+%zu, %zu:i64\n", to, from,
                    8 * random.below(8), size);
        }
    }

    /* `(a, b, ...)`, or nothing for no values */
    void arguments(const std::array<size_t, 3> &of, size_t count,
                   const Values &values)
    {
        for (size_t k = 0; k < count; k++) {
            const char *before = ", ";
            if (!k)
                before = "(";
            fprintf(out, "%s%s", before, operand(of[k], values).data());
        }
        if (count)
            putc(')', out);
        putc('\n', out);
    }
    /* the block where the ways meet, whose parameters are new values */
    void join(int block, const std::array<size_t, 3> &of, size_t count,
              Values *values)
    {
        fprintf(out, "b%d", block);
        for (size_t k = 0; k < count; k++) {
            const char *before = ", ";
            if (!k)
                before = "(";
            fprintf(out, "%sv%d:%s", before, next_value, types[of[k]].name);
            values->add(of[k], next_value++);
        }
        if (count)
            putc(')', out);
        fputs(":\n", out);
    }
    /* a comparison most often, as a branch's condition is */
    Operand condition(Values *values)
    {
        constexpr std::array<const char *, 7> comparisons = {
            "i:icmp.eq %i, %i",   "i:icmp.slt %i, %i",
            "i:icmp.ult %l, %l",  "i:icmp.ne %l, 0",
            "i:icmp.sgt %i, #20", "i:and %i, #8|i:icmp.ne @1, 0",
            "i:fcmp.olt %d, %d"};
        if (chance(10))
            return operand(I32, *values);
        if (chance(
                15)) { /* (next to a step of what is compared, which wraps or cannot) */
            constexpr std::array<const char *, 6> steps = {
                "i:icmp.sgt %i, #9|i:add ~1, 2147483000",
                "i:icmp.slt %i, #9|i:add ~1, -2147483000",
                "i:and %i, 3|i:icmp.sgt @1, #3|i:sub @1, 1 nsw",
                "i:and %i, 3|i:icmp.slt @1, #3|i:add @1, 1 nsw",
                "i:and %i, 3|i:icmp.sge @1, #3|i:sub @1, 1 nsw",
                "i:and %i, 3|i:icmp.eq @1, #4|i:sub @1, 1"};
            const int step =
                compute(steps[random.below(steps.size())], *values);
            values->add(I32, step);
            return value_named(step - 1);
        }
        size_t count = comparisons.size();
        if (!floats)
            count--;
        return value_named(compute(comparisons[random.below(count)], *values));
    }
    void way(int depth, int meet, const std::array<size_t, 3> &of, size_t count,
             Values values)
    {
        if (chance(3)) {
            statements(depth + 1, 1, &values);
            fprintf(out, "  ret %s\n", operand(I64, values).data());
            return;
        }
        if (chance(2)) {
            fputs("  trap\n", out);
            return;
        }
        if (chance(65))
            statements(depth + 1, 1 + random.below(4), &values);
        fprintf(out, "  br b%d", meet);
        arguments(of, count, values);
    }
    /* what __builtin_assume leaves: a square is never 2 modulo 4, which no pass works out, and the way
       where it is comes to an unreachable trap.  The interpreter stops there if a pass has it wrong */
    void assumption(Values *values)
    {
        const int dead = block_make(), after = block_make(), v = next_value;
        const Operand x =
            value_named(values->value[I32][random.below(values->count[I32])]);
        std::array<int, 2> ways = {after, dead};
        const char *test = "ne";

        if (chance(50)) {
            test = "eq";
            std::swap(ways[0], ways[1]);
        }
        next_value += 3;
        fprintf(out,
                "  v%d:i32 = mul %s, %s\n  v%d:i32 = and v%d, 3\n"
                "  v%d:i32 = icmp.%s v%d, 2\n  brif v%d, b%d, b%d\n"
                "b%d:\n  trap unreachable\nb%d:\n",
                v, x.data(), x.data(), v + 1, v, v + 2, test, v + 1, v + 2,
                ways[0], ways[1], dead, after);
        values->add(I32, v + 1);
    }
    /* `if (p && q) x = y`: two compares, and three ways to where they meet, two of them with the same value */
    void joined_tests(Values *values)
    {
        const int first = next_block, v = next_value;
        next_block += 5;
        next_value += 3;
        std::array<Operand, 6> x = {};
        for (Operand &each : x)
            each = operand(I32, *values);
        fprintf(out,
                "  v%d:i32 = icmp.slt %s, %s\n  brif v%d, b%d, b%d\n"
                "b%d:\n  v%d:i32 = icmp.ult %s, %s\n  brif v%d, b%d, b%d\n",
                v, x[0].data(), x[1].data(), v, first, first + 1, first, v + 1,
                x[2].data(), x[3].data(), v + 1, first + 2, first + 3);
        for (const int k : {1, 2, 3})
            fprintf(out, "b%d:\n  br b%d(%s)\n", first + k, first + 4,
                    x[k == 2 ? 4 : 5].data());
        fprintf(out, "b%d(v%d:i32):\n", first + 4, v + 2);
        values->add(I32, v + 2);
    }
    void branch(int depth, Values *values)
    {
        if (chance(10)) {
            joined_tests(values);
            return;
        }
        const std::array<size_t, 3> of = {type_any(), type_any(), type_any()};
        const size_t count = random.below(4);
        const int one = block_make(), other = block_make(), meet = block_make();
        Operand which = condition(values);
        const char *hint = "";
        if (chance(20)) { /* __builtin_expect, half the time of two joined */
            hint = chance(50) ? " likely" : " unlikely";
            if (chance(50)) {
                const Operand also = condition(values);
                const int v = next_value++;
                if (chance(50))
                    fprintf(out, "  v%d:i32 = select %s, %s, 0\n", v,
                            which.data(), also.data());
                else
                    fprintf(out, "  v%d:i32 = select %s, 1, %s\n", v,
                            which.data(), also.data());
                which = value_named(v);
            }
        }
        fprintf(out, "  brif %s, b%d, b%d%s\nb%d:\n", which.data(), one, other,
                hint, one);
        way(depth, meet, of, count, *values);
        fprintf(out, "b%d:\n", other);
        if (chance(30)) { /* (another test before the ways meet) */
            const int third = block_make(), last = block_make();
            Values here = *values;
            const Operand again = condition(&here);
            fprintf(out, "  brif %s, b%d, b%d\nb%d:\n", again.data(), third,
                    last, third);
            way(depth, meet, of, count, *values);
            fprintf(out, "b%d:\n", last);
        }
        fprintf(out, "  br b%d", meet); /* (so that it is always reached) */
        arguments(of, count, *values);
        join(meet, of, count, values);
    }
    /* a switch some of whose cases do for their number what the default does */
    void switch_of_defaults(Values *values)
    {
        constexpr std::array<const char *, 3> operations = {"add", "xor",
                                                            "mul"};
        const Operand x = operand(I64, *values), y = operand(I64, *values);
        const char *operation = operations[random.below(operations.size())];
        const int ways = 4, first = next_block, v = next_value;
        next_block += ways + 1;
        next_value += ways + 3;
        fprintf(out, "  v%d:i64 = and %s, 7:i64\n  switch v%d, b%d [", v,
                y.data(), v, first);
        for (int k = 1; k < ways; k++)
            fprintf(out, "%s%d: b%d", k == 1 ? "" : ", ", k, first + k);
        fputs("]\n", out);
        for (int k = 0; k < ways; k++) {
            Operand number = {};
            snprintf(number.data(), number.size(), "%d:i64",
                     chance(70) ? k : k + 1);
            if (!k)
                number = value_named(v);
            fprintf(out, "b%d:\n  v%d:i64 = %s %s, %s\n  br b%d(v%d, %s)\n",
                    first + k, v + 1 + k, operation, x.data(), number.data(),
                    first + ways, v + 1 + k, number.data());
        }
        fprintf(out, "b%d(v%d:i64, v%d:i64):\n", first + ways, v + ways + 1,
                v + ways + 2);
        values->add(I64, v + ways + 1);
        values->add(I64, v + ways + 2);
    }
    void switch_of_values(int depth, Values *values)
    {
        std::array<size_t, 3> of = {type_any(), random.below(2), 0};
        const size_t count = 1 + random.below(2);
        const size_t cases = 2 + random.below(5);
        /* (only numbers, of any size: a table of them) */
        const bool chooses = chance(30);
        const bool computes = !chooses && chance(40);
        const bool is_decided = chance(10);
        const int first = next_block,
                  meet = first + static_cast<int>(cases) + 1;
        const int selector = compute("i:and %i, 7", *values);
        next_block = meet + 1;
        if (chooses)
            of[0] = random.below(2);
        if (is_decided) /* (as inlining leaves one) */
            fprintf(out, "  switch %zu:i32, b%d [", random.below(8),
                    first + static_cast<int>(cases));
        else
            fprintf(out, "  switch v%d, b%d [", selector,
                    first + static_cast<int>(cases));
        for (size_t k = 0; k < cases; k++) {
            const char *before = ", ";
            if (!k)
                before = "";
            fprintf(out, "%s%zu: b%d", before, k, first + static_cast<int>(k));
        }
        fputs("]\n", out);
        for (size_t k = 0; k <= cases; k++) {
            Values here = *values;
            fprintf(out, "b%d:\n", first + static_cast<int>(k));
            if (computes)
                statements(depth + 1, 1, &here);
            fprintf(out, "  br b%d", meet);
            if (chooses)
                numbers(of, count);
            else
                arguments(of, count, here);
        }
        join(meet, of, count, values);
    }

    /* the arguments of a jump, each a number of 4 to 31 bits */
    void numbers(const std::array<size_t, 3> &of, size_t count)
    {
        const auto down = static_cast<uint32_t>(1 + random.below(28));

        for (size_t k = 0; k < count; k++) {
            const auto bits = static_cast<uint32_t>(random.below(1u << 31));
            const char *before = ", ";
            if (!k)
                before = "(";
            fprintf(out, "%s%d:%s", before,
                    static_cast<int>(bits >> down) - (8 << (31 - down) / 4),
                    types[of[k]].name);
        }
        fputs(")\n", out);
    }

    /* a loop of a few rounds that tests in front or behind and carries up to three values */
    void loop(int depth, Values *values)
    {
        /* (the largest ones: the counter wraps, or nearly) */
        constexpr std::array<long long, 4> far = {2147483643, -2147483646, -4,
                                                  4294967292};
        const size_t counter = random.below(2);
        const char *type = types[counter].name;
        const bool down = chance(30), behind = chance(50);
        const bool is_far = chance(20);
        const std::array<size_t, 3> of = {type_any(), type_any(), type_any()};
        const size_t carried = random.below(4);
        const int head = block_make(), body = block_make(),
                  latch = block_make(), after = block_make();
        const auto rounds = static_cast<long long>(1 + random.below(9));
        auto by = static_cast<long long>(1 + random.below(3));
        long long start = static_cast<long long>(random.below(6)) - 3;
        const char *stay = "ne", *flag = "";
        if (down)
            by = -by;
        if (is_far)
            start = far[random.below(far.size() - (counter == I32))];
        long long end = start + by * rounds;
        if (counter == I32)
            end = static_cast<int>(static_cast<unsigned>(end));
        if (!is_far && chance(60))
            flag = " nsw";
        Operand bound = {};
        const size_t test_kind = random.below(4);
        if (!is_far && down && test_kind) {
            stay = "sgt";
            if (test_kind == 2)
                stay = "sge";
            if (test_kind == 3 && end >= 0)
                stay = "ugt";
        } else if (!is_far && test_kind) {
            constexpr std::array<const char *, 4> tests = {"slt", "sle", "ult",
                                                           "ule"};
            size_t kinds = 2; /* (unsigned: a bound that is no huge number) */
            if (end > by)
                kinds = 4;
            stay = tests[random.below(kinds)];
        }
        if (by > 1 && stay[0] != 'n') /* (no multiple of the step) */
            end -=
                static_cast<long long>(random.below(static_cast<size_t>(by)));
        if (by < -1 && stay[0] == 's')
            end +=
                static_cast<long long>(random.below(static_cast<size_t>(-by)));
        snprintf(bound.data(), bound.size(), "%lld:%s", end, type);
        if ((stay[0] == 's' || (stay[0] == 'u' && !down)) &&
            chance(40)) { /* (one that is no constant) */
            const char *masked = "i:and %i, 7";
            if (counter == I64)
                masked = "l:and %l, 7";
            else if (!down && chance(40)) /* (often where the counter starts) */
                masked = "i:and %i, 1";
            if (down && counter == I64)
                masked = "l:and %l, 7|l:neg @1";
            else if (down)
                masked = "i:and %i, 7|i:neg @1";
            bound = value_named(compute(masked, *values));
        }

        /* (a test behind the rounds has another in front of them, as a `for` has) */
        const Values outside = *values;
        int fixed = 0; /* a small number from in front of the loop */
        if (!is_far)
            fixed = compute("i:and %i, 15", *values);
        const bool guarded = behind && chance(50);
        if (guarded) {
            const int enter = block_make(), test = next_value++;
            fprintf(out,
                    "  v%d:i32 = icmp.%s %lld:%s, %s\n"
                    "  brif v%d, b%d, b%d\nb%d:\n",
                    test, stay,
                    start + static_cast<long long>(random.below(3)) - 1, type,
                    bound.data(), test, enter, after, enter);
        }
        fprintf(out, "  br b%d(%lld:%s", head, start, type);
        for (size_t k = 0; k < carried; k++)
            fprintf(out, ", %s", operand(of[k], *values).data());
        const int i = next_value++;
        fprintf(out, ")\nb%d(v%d:%s", head, i, type);
        for (size_t k = 0; k < carried; k++) {
            fprintf(out, ", v%d:%s", next_value, types[of[k]].name);
            values->add(of[k], next_value++);
        }
        fputs("):\n", out);
        const bool read = chance(60); /* the counter, by more than the test */
        if (read)
            values->add(counter, i);
        int test = 0;
        if (!behind) {
            test = next_value++;
            fprintf(out,
                    "  v%d:i32 = icmp.%s v%d, %s\n  brif v%d, b%d, b%d\nb%d:\n",
                    test, stay, i, bound.data(), test, body, after, body);
        }
        Values inside = *values;
        if (read && chance(70))
            counted_accesses(i, counter, fixed, &inside);
        if (chance(20))
            load_beside_store(&inside);
        if (fixed && chance(20))
            load_of_row(fixed, &inside);
        statements(depth + 1, random.below(5), &inside);
        const int next = next_value++;
        fprintf(out, "  v%d:%s = add v%d, %lld:%s%s\n", next, type, i, by, type,
                flag);
        if (behind) {
            test = next_value++;
            /* (the counter itself is compared too, `while (n--)`) */
            fprintf(out,
                    "  v%d:i32 = icmp.%s v%d, %s\n  brif v%d, b%d, b%d\nb%d:\n",
                    test, stay, next, bound.data(), test, latch, after, latch);
        }
        fprintf(out, "  br b%d(v%d", head, next);
        for (size_t k = 0; k < carried; k++)
            fprintf(out, ", %s", operand(of[k], inside).data());
        fprintf(out, ")\nb%d:\n", after);
        if (guarded)
            *values = outside;
        else if (behind && chance(50))
            *values = inside; /* (its blocks are on the way here) */
    }
    /* a load of a row that the loop does not change: its address is made again in each round */
    void load_of_row(int row, Values *values)
    {
        fprintf(out,
                "  v%d:i64 = ext.4u v%d\n  v%d:i64 = mul v%d, 4:i64\n"
                "  v%d:ptr = ptradd %s, v%d\n  v%d:i64 = load.4u v%d\n",
                next_value, row, next_value + 1, next_value, next_value + 2,
                base_any().data(), next_value + 1, next_value + 3,
                next_value + 2);
        values->add(I64, next_value + 3);
        next_value += 4;
    }
    /* one place read, and another written that may have bytes of it: what a loop cannot do once in front */
    void load_beside_store(Values *values)
    {
        constexpr std::array<const char *, 4> widths = {"1", "2", "4", "8"};
        const Operand base = base_any();
        const char *load = "i64 = load.8u";
        if (chance(50))
            load = "i64 = load.4u";
        const Operand value = operand(I64, *values);
        fprintf(out,
                "  v%d:ptr = ptradd %s, 8:i64\n  v%d:%s v%d\n"
                "  v%d:ptr = ptradd %s, %zu:i64\n  store.%s v%d, %s\n",
                next_value, base.data(), next_value + 1, load, next_value,
                next_value + 2, base.data(), random.below(20),
                widths[random.below(widths.size())], next_value + 2,
                value.data());
        values->add(I64, next_value + 1);
        next_value += 3;
    }
    /* loads and stores outside the frame at the counter's multiples, with something added that does not change in the
       loop: wherever a counter that wraps leads, there is memory */
    void counted_accesses(int i, size_t counter, int near, Values *values)
    {
        constexpr std::array<size_t, 5> scales = {1, 4, 8, 12, 32};
        const size_t scale = scales[random.below(scales.size())];
        const size_t count = 1 + random.below(3);
        int index = i;
        if (counter == I32) {
            const char *sign = "s";
            if (chance(40))
                sign = "u";
            if (chance(30)) {
                constexpr std::array<const char *, 3> sums = {"add", "sub",
                                                              "xor"};
                const Operand other = operand(I32, *values);
                fprintf(out, "  v%d:i32 = %s v%d, %s\n", next_value,
                        sums[random.below(sums.size())], i, other.data());
                i = next_value++;
            } else if (near && chance(40)) {
                const char *sum = "add v%d, v%d";
                const int fixed = near;
                if (chance(30))
                    sum = "sub v%d, v%d";
                fprintf(out, "  v%d:i32 = ", next_value);
                if (chance(30)) /* (the fixed one first) */
                    fprintf(out, sum, fixed, i);
                else
                    fprintf(out, sum, i, fixed);
                fputs(" nsw\n", out);
                i = next_value++;
            }
            index = next_value++;
            fprintf(out, "  v%d:i64 = ext.4%s v%d\n", index, sign, i);
        }
        if (chance(30)) {
            fprintf(out, "  v%d:i64 = add v%d, v%zu\n", next_value, index,
                    2 + random.below(2));
            index = next_value++;
        }
        for (size_t k = 0; k < count; k++) {
            const size_t type = random.below(4);
            const int scaled = next_value++, at = next_value++;
            fprintf(out,
                    "  v%d:i64 = mul v%d, %zu:i64\n"
                    "  v%d:ptr = ptradd v%zu, v%d\n",
                    scaled, index, scale, at, random.below(2), scaled);
            if (chance(50)) {
                const char *sign = "";
                if (type <= I64)
                    sign = "u";
                fprintf(out, "  v%d:%s = load.%zu%s v%d\n", next_value,
                        types[type].name, types[type].size, sign, at);
                values->add(type, next_value++);
            } else {
                const Operand value = operand(type, *values);
                fprintf(out, "  store.%zu v%d, %s\n", types[type].size, at,
                        value.data());
            }
        }
    }

    /* a loop that carries two or four floats, each two computed alike from two side by side in memory: the least and the
       largest of points */
    void pair_loop(Values *values)
    {
        constexpr std::array<const char *, 4> operations = {"fmin", "fmax",
                                                            "fadd", "fmul"};
        size_t type = 2;
        if (chance(20))
            type = 3;
        const char *name = types[type].name;
        const size_t size = types[type].size, slot = random.below(SLOTS),
                     pairs = 1 + random.below(2);
        const int head = block_make(), latch = block_make(),
                  after = block_make();
        fprintf(out, "  br b%d(0:i64", head);
        for (size_t k = 0; k < 2 * pairs; k++)
            fprintf(out, ", %s", operand(type, *values).data());
        const int i = next_value++, carried = next_value;
        fprintf(out, ")\nb%d(v%d:i64", head, i);
        for (size_t k = 0; k < 2 * pairs; k++)
            fprintf(out, ", v%d:%s", next_value++, name);
        const int v = next_value;
        next_value += 7;
        fprintf(out,
                "):\n  v%d:i32 = icmp.slt v%d, %zu:i64\n"
                "  brif v%d, b%d, b%d\nb%d:\n"
                "  v%d:i64 = mul v%d, %zu:i64\n  v%d:ptr = ptradd $%zu, v%d\n"
                "  v%d:%s = load.%zu v%d\n  v%d:ptr = ptradd v%d, %zu:i64\n"
                "  v%d:%s = load.%zu v%d\n",
                v, i, 1 + random.below(6), v, latch, after, latch, v + 1, i,
                2 * size, v + 2, slot, v + 1, v + 3, name, size, v + 2, v + 4,
                v + 2, size, v + 5, name, size, v + 4);
        const int made = next_value;
        for (size_t pair = 0; pair < pairs; pair++) {
            const char *operation = operations[random.below(operations.size())];
            for (size_t lane = 0; lane < 2; lane++) {
                const int k = static_cast<int>(2 * pair + lane);
                fprintf(out, "  v%d:%s = %s v%d, v%d\n", next_value++, name,
                        operation, carried + k,
                        v + 3 + 2 * static_cast<int>(lane));
            }
        }
        fprintf(out, "  v%d:i64 = add v%d, 1:i64 nsw\n  br b%d(v%d", v + 6, i,
                head, v + 6);
        for (size_t k = 0; k < 2 * pairs; k++) {
            fprintf(out, ", v%d", made + static_cast<int>(k));
            values->add(type, carried + static_cast<int>(k));
        }
        fprintf(out, ")\nb%d:\n", after);
        if (chance(50)) { /* (both used alike and stored side by side) */
            const Operand by = operand(type, *values);
            const size_t to = random.below(SLOTS), offset = 8 * random.below(8);
            for (size_t lane = 0; lane < 2; lane++) {
                fprintf(out,
                        "  v%d:%s = fmul v%d, %s\n  store.%zu $%zu+%zu, v%d\n",
                        next_value, name, carried + static_cast<int>(lane),
                        by.data(), size, to, offset + lane * size, next_value);
                next_value++;
            }
        }
    }
    /* thousands of rounds of a step so large that the counter may wrap before the test ends the loop */
    void wrapping_loop(Values *values)
    {
        const size_t step = 1048573,
                     short_of = step / 2 + random.below(step / 2);
        const int head = block_make(), latch = block_make(),
                  after = block_make();
        const char *test = "ult", *sign = "u";
        long long bound = -static_cast<long long>(short_of);
        if (chance(50)) { /* (past 2^31, as a signed one) */
            test = "slt";
            sign = "s";
            bound += 2147483648LL;
        }
        const int v = next_value;
        next_value += 7;
        fprintf(out,
                "  br b%d(%zu:i32, 0:i64)\nb%d(v%d:i32, v%d:i64):\n"
                "  v%d:i32 = icmp.%s v%d, %lld:i32\n"
                "  brif v%d, b%d, b%d\nb%d:\n"
                "  v%d:i64 = ext.4%s v%d\n  v%d:i64 = mul v%d, %zu:i64\n"
                "  v%d:i64 = add v%d, v%d\n  v%d:i32 = add v%d, %zu:i32\n"
                "  br b%d(v%d, v%d)\nb%d:\n",
                head, random.below(step), head, v, v + 1, v + 2, test, v, bound,
                v + 2, latch, after, latch, v + 3, sign, v, v + 4, v + 3,
                size_t{8} << random.below(4), v + 5, v + 1, v + 4, v + 6, v,
                step, head, v + 6, v + 5, after);
        values->add(I64, v + 1);
    }
    /* a loop whose test is of a multiple of its counter, which now and then wraps around before the loop ends */
    void scaled_loop(Values *values)
    {
        constexpr std::array<const char *, 4> stays = {"ult", "ule", "slt",
                                                       "sle"};
        constexpr std::array<const char *, 4> leaves = {"uge", "ugt", "sge",
                                                        "sgt"};
        const size_t type = random.below(2);
        const char *name = types[type].name;
        const int head = block_make(), work = block_make(),
                  after = block_make();
        const size_t test = random.below(stays.size());
        const char *condition = stays[test];
        int taken = work, other = after;
        std::array<char, 40> product = {};
        size_t limit = random.below(200);
        if (chance(30)) {
            condition = leaves[test];
            std::swap(taken, other);
        }
        if (chance(50))
            snprintf(product.data(), product.size(), "shl v%d, %zu:%s",
                     next_value, 1 + random.below(4), name);
        else
            snprintf(product.data(), product.size(), "mul v%d, %zu:%s",
                     next_value, 2 + random.below(11), name);
        if (type == I32 && test < 2 && chance(70)) {
            snprintf(product.data(), product.size(), "mul v%d, 1000000007:i32",
                     next_value);
            limit = 2900000000 + random.below(1200000000);
        }
        const int counter = next_value;
        next_value += 4;
        fprintf(out,
                "  br b%d(%zu:%s, 0:%s)\nb%d(v%d:%s, v%d:%s):\n"
                "  v%d:%s = %s\n  v%d:i32 = icmp.%s v%d, %zu:%s\n"
                "  brif v%d, b%d, b%d\nb%d:\n",
                head, random.below(4), name, name, head, counter, name,
                counter + 1, name, counter + 2, name, product.data(),
                counter + 3, condition, counter + 2, limit, name, counter + 3,
                taken, other, work);
        fprintf(out,
                "  v%d:%s = mul v%d, 3:%s\n  v%d:%s = add v%d, v%d\n"
                "  v%d:%s = add v%d, %zu:%s\n  br b%d(v%d, v%d)\nb%d:\n",
                next_value, name, counter + 1, name, next_value + 1, name,
                next_value, counter, next_value + 2, name, counter,
                1 + random.below(4), name, head, next_value + 2, next_value + 1,
                after);
        next_value += 3;
        values->add(type, counter + 1);
    }
    /* a number put together from bytes side by side, in either order; sometimes one is another byte, or a store that
       may write one is between the loads */
    void bytes_joined(Values *values)
    {
        const size_t type = random.below(2);
        const size_t count = size_t{2} << random.below(2 + type);
        const bool reversed = chance(40);
        const Operand base = base_any();
        const size_t offset = random.below(16);
        const char *name = types[type].name, *join = "or";
        size_t stored = count, wrong = count;
        int sum = 0;
        if (chance(30))
            join = "add";
        if (chance(30))
            stored = random.below(count);
        else if (chance(15))
            wrong = random.below(count);
        for (size_t i = 0; i < count; i++) {
            size_t at = offset + i + (i == wrong);
            if (reversed)
                at = offset + count - 1 - i + (i == wrong);
            fprintf(out,
                    "  v%d:ptr = ptradd %s, %zu:i64\n"
                    "  v%d:%s = load.1u v%d\n",
                    next_value, base.data(), at, next_value + 1, name,
                    next_value);
            int byte = next_value + 1;
            next_value += 2;
            if (i == stored) { /* (to a byte that is loaded already) */
                const size_t old = random.below(i + 1);
                size_t to = offset + old;
                if (reversed)
                    to = offset + count - 1 - old;
                const Operand value = operand(I32, *values);
                fprintf(out,
                        "  v%d:ptr = ptradd %s, %zu:i64\n"
                        "  store.1 v%d, %s\n",
                        next_value, base.data(), to, next_value, value.data());
                next_value++;
            }
            if (i) {
                fprintf(out,
                        "  v%d:%s = shl v%d, %zu:%s\n  v%d:%s = %s v%d, v%d\n",
                        next_value, name, byte, 8 * i, name, next_value + 1,
                        name, join, sum, next_value);
                next_value += 2;
                byte = next_value - 1;
            }
            sum = byte;
        }
        result_store(sum, types[type].size);
        values->add(type, sum);
    }
    /* two numbers of a few words added or subtracted, with the carries as C has them; sometimes a compare asks
       something else, or a sum is read once more */
    void words_added(Values *values)
    {
        const size_t type = random.below(2);
        const char *name = types[type].name, *operation = "add", *join = "or";
        const size_t count = 1 + random.below(4);
        const bool subtracts = chance(40);
        size_t wrong = count;
        int carry = 0;
        if (subtracts)
            operation = "sub";
        if (chance(30))
            join = "add";
        if (chance(20))
            wrong = random.below(count);
        for (size_t i = 0; i < count; i++) {
            const Operand x = operand(type, *values),
                          y = operand(type, *values);
            const int sum = next_value++;
            fprintf(out, "  v%d:%s = %s %s, %s\n", sum, name, operation,
                    x.data(), y.data());
            const char *test = "ult";
            if (i == wrong)
                test = "ule";
            const int first = next_value++;
            if (subtracts)
                fprintf(out, "  v%d:i32 = icmp.%s %s, %s\n", first, test,
                        x.data(), y.data());
            else
                fprintf(out, "  v%d:i32 = icmp.%s v%d, %s\n", first, test, sum,
                        x.data());
            int total = sum;
            if (!carry) {
                carry = first;
            } else {
                int bit = carry;
                if (type != I32) {
                    bit = next_value++;
                    fprintf(out, "  v%d:%s = ext.4u v%d\n", bit, name, carry);
                }
                total = next_value++;
                fprintf(out, "  v%d:%s = %s v%d, v%d\n", total, name, operation,
                        sum, bit);
                if (i + 1 < count || chance(50)) {
                    const int second = next_value;
                    next_value += 2;
                    if (subtracts)
                        fprintf(out, "  v%d:i32 = icmp.ult v%d, v%d\n", second,
                                sum, bit);
                    else
                        fprintf(out, "  v%d:i32 = icmp.ult v%d, v%d\n", second,
                                total, sum);
                    carry = second + 1;
                    fprintf(out, "  v%d:i32 = %s v%d, v%d\n", carry, join,
                            first, second);
                }
                if (chance(10))
                    values->add(type, sum);
            }
            result_store(total, types[type].size);
            values->add(type, total);
        }
        result_store(carry, 4);
        values->add(I32, carry);
    }
    /* neighbours in memory added up, from any of them on; sometimes one is further away, or a store that may write one
       is between the loads */
    void neighbours_added(Values *values)
    {
        const size_t type = random.below(2), size = types[type].size;
        const char *name = types[type].name;
        const size_t count = 6 + random.below(8), from = random.below(count);
        const Operand base = value_named(static_cast<int>(random.below(2)));
        const size_t offset = size * random.below(4);
        size_t stored = count, wrong = count;
        if (chance(15))
            stored = random.below(count);
        else if (chance(15))
            wrong = random.below(count);
        Operand sum = operand(type, *values);
        for (size_t i = 0; i < count; i++) {
            size_t at = offset + (i + from) % count * size;
            if (i == wrong)
                at += count * size;
            fprintf(out,
                    "  v%d:ptr = ptradd %s, %zu:i64\n"
                    "  v%d:%s = load.%zu v%d\n"
                    "  v%d:%s = add %s, v%d\n",
                    next_value, base.data(), at, next_value + 1, name, size,
                    next_value, next_value + 2, name, sum.data(),
                    next_value + 1);
            sum = value_named(next_value + 2);
            if (i == stored)
                fprintf(out, "  store.%zu v%d, %s\n", size, next_value,
                        sum.data());
            next_value += 3;
        }
        const int total = next_value - 1;
        result_store(total, size);
        values->add(type, total);
    }
    /* a number computed from two in memory at offset, or one of them and a constant: its value */
    int side_of_compare(const char *operation, size_t offset,
                        const char *constant)
    {
        const int v = next_value;
        next_value += 5;
        fprintf(out, "  v%d:ptr = ptradd v0, %zu:i64\n  v%d:f32 = load.4 v%d\n",
                v, offset, v + 1, v);
        if (constant) {
            fprintf(out, "  v%d:f32 = %s v%d, %s:f32\n", v + 4, operation,
                    v + 1, constant);
            return v + 4;
        }
        fprintf(out,
                "  v%d:ptr = ptradd v1, %zu:i64\n  v%d:f32 = load.4 v%d\n"
                "  v%d:f32 = %s v%d, v%d\n",
                v + 2, offset, v + 3, v + 2, v + 4, operation, v + 1, v + 3);
        return v + 4;
    }
    /* whether both, or one, of two comparisons of numbers side by side in memory hold: do two rectangles overlap */
    void compare_chain(Values *values)
    {
        constexpr std::array<const char *, 4> operations = {"fmin", "fmax",
                                                            "fadd", "fsub"};
        constexpr std::array<const char *, 4> conditions = {"olt", "ole", "ogt",
                                                            "oeq"};
        const char *left = operations[random.below(operations.size())];
        const char *right = operations[random.below(operations.size())];
        const char *condition_code =
            conditions[random.below(conditions.size())];
        const char *constant = nullptr;
        if (chance(25))
            constant = "0x1.8p+1";
        const int second = block_make(), meet = block_make(),
                  other = block_make();
        const bool any = chance(40);
        const size_t at = 4 * random.below(4), at_right = 4 * random.below(6);
        size_t beside = 4;
        if (chance(10)) /* (no pair) */
            beside = 8;
        const int first_left = side_of_compare(left, at, nullptr),
                  first_right = side_of_compare(right, at_right, constant),
                  second_left = side_of_compare(left, at + beside, nullptr);
        Operand limit =
            value_named(side_of_compare(right, at_right + beside, constant));
        if (chance(10))
            limit = operand(2, *values);
        const int v = next_value;
        next_value += 3;
        fprintf(out, "  v%d:i32 = fcmp.%s v%d, v%d\n", v, condition_code,
                first_left, first_right);
        if (any)
            fprintf(out, "  brif v%d, b%d, b%d\n", v, other, second);
        else
            fprintf(out, "  brif v%d, b%d, b%d\n", v, second, other);
        fprintf(out,
                "b%d:\n  v%d:i32 = fcmp.%s v%d, %s\n  br b%d(v%d)\n"
                "b%d:\n  br b%d(%d:i32)\nb%d(v%d:i32):\n",
                second, v + 1, condition_code, second_left, limit.data(), meet,
                v + 1, other, meet, static_cast<int>(any), meet, v + 2);
        values->add(I32, v + 2);
    }

    /* a loop over the elements of one array that stores to another, or sums them */
    void array_loop(Values *values)
    {
        const ElementWork &work =
            element_works[random.below(element_works.size())];
        const size_t type = type_of(work.type);
        const char *name = types[type].name;
        const size_t most = std::min<size_t>(64 / work.size, 20);
        const bool sums = chance(45), pointer = chance(25),
                   stores = !sums || chance(50);
        const Operand from = base_any();
        Operand to = base_any();
        /* (the same one often: at a distance that a pass has to look at) */
        if (chance(50))
            to = from;
        const size_t from_offset = work.size * random.below(24 / work.size + 1),
                     to_offset = work.size * random.below(24 / work.size + 1);
        const int head = block_make(), body = block_make(),
                  after = block_make();
        Operand bound = {};
        snprintf(bound.data(), bound.size(), "%zu:i64", 1 + random.below(most));
        if (chance(50)) {
            const Operand any = operand(I64, *values);
            size_t mask = 7;
            if (most > 15)
                mask = 15;
            fprintf(out, "  v%d:i64 = and %s, %zu:i64\n", next_value,
                    any.data(), mask);
            bound = value_named(next_value++);
        }
        const int load_base = next_value++;
        int store_base = next_value++;
        fprintf(out,
                "  v%d:ptr = ptradd %s, %zu:i64\n  v%d:ptr = ptradd %s, "
                "%zu:i64\n",
                load_base, from.data(), from_offset, store_base, to.data(),
                to_offset);
        if (chance(30)) { /* (at one known only when it runs) */
            const Operand any = operand(I64, *values);
            fprintf(out,
                    "  v%d:i64 = and %s, %zu:i64\n"
                    "  v%d:ptr = ptradd v%d, v%d\n",
                    next_value, any.data(), 32 - work.size, next_value + 1,
                    store_base, next_value);
            store_base = next_value + 1;
            next_value += 2;
        }
        const Operand sum_start = operand(type, *values);
        const int i = next_value++, carried = next_value++, test = next_value++;
        size_t start = 0;
        if (chance(25))
            start = random.below(4);
        fprintf(out, "  br b%d(%zu:i64", head, start);
        if (sums)
            fprintf(out, ", %s", sum_start.data());
        if (pointer && !sums)
            fprintf(out, ", v%d", load_base);
        fprintf(out, ")\nb%d(v%d:i64", head, i);
        if (sums)
            fprintf(out, ", v%d:%s", carried, name);
        if (pointer && !sums)
            fprintf(out, ", v%d:ptr", carried);
        fprintf(out,
                "):\n  v%d:i32 = icmp.slt v%d, %s\n"
                "  brif v%d, b%d, b%d\nb%d:\n",
                test, i, bound.data(), test, body, after, body);
        const int scaled = next_value++;
        fprintf(out, "  v%d:i64 = mul v%d, %zu:i64\n", scaled, i, work.size);
        int source = carried;
        if (!pointer || sums) {
            source = next_value++;
            fprintf(out, "  v%d:ptr = ptradd v%d, v%d\n", source, load_base,
                    scaled);
        }
        const int element = next_value++;
        fprintf(out, "  v%d:%s = load.%s v%d\n", element, name, work.access,
                source);
        int made = compute(work.work, *values, value_named(element).data());
        if (stores) {
            const int target = next_value++;
            if (chance(25)) { /* (another place of the same array is read) */
                fprintf(out,
                        "  v%d:ptr = ptradd v%d, %zu:i64\n"
                        "  v%d:%s = load.%s v%d\n  v%d:%s = %s v%d, v%d\n",
                        next_value, source, work.size * (1 + random.below(3)),
                        next_value + 1, name, work.access, next_value,
                        next_value + 2, name, work.sum, made, next_value + 1);
                made = next_value + 2;
                next_value += 3;
            }
            fprintf(out, "  v%d:ptr = ptradd v%d, v%d\n  store.%zu v%d, v%d\n",
                    target, store_base, scaled, work.size, target, made);
            if (sums) { /* (what is read behind the store is summed) */
                fprintf(out,
                        "  v%d:ptr = ptradd v%d, %zu:i64\n"
                        "  v%d:%s = load.%s v%d\n",
                        next_value, source, work.size * random.below(4),
                        next_value + 1, name, work.access, next_value);
                made = next_value + 1;
                next_value += 2;
            }
        }
        const int next = next_value++;
        int sum = 0;
        fprintf(out, "  v%d:i64 = add v%d, 1:i64 nsw\n", next, i);
        if (sums) {
            sum = next_value++;
            fprintf(out, "  v%d:%s = %s v%d, v%d\n", sum, name, work.sum,
                    carried, made);
        }
        if (pointer && !sums) {
            sum = next_value++;
            fprintf(out, "  v%d:ptr = ptradd v%d, %zu:i64\n", sum, carried,
                    work.size);
        }
        fprintf(out, "  br b%d(v%d", head, next);
        if (sum)
            fprintf(out, ", v%d", sum);
        fprintf(out, ")\nb%d:\n", after);
        if (sums)
            values->add(type, carried);
    }

    /* value is one of those the runs are compared by, whatever becomes of it */
    void result_store(int value, size_t size)
    {
        fprintf(out, "  v%d:ptr = ptradd v0, %zu:i64\n  store.%zu v%d, v%d\n",
                next_value, 512 + 8 * random.below(16), size, next_value,
                value);
        next_value++;
    }
    /* a loop to the first element that compares some way with a key, by an index or a pointer; one without a bound
       finds the key, which is stored in front of it */
    void search_loop(Values *values)
    {
        constexpr std::array<const char *, 6> misses = {"ne",  "ne",  "eq",
                                                        "slt", "ugt", "sge"};
        const size_t width = size_t{1} << random.below(3);
        const size_t offset = width * random.below(16 / width + 1);
        const bool pointer = chance(30), bounded = chance(75);
        const size_t counter = random.below(2);
        const char *type = types[counter].name, *sign = "u", *miss = "ne";
        const char *stay = "ult";
        Operand base = base_any();
        if (!bounded) /* (the vectors read past the key: not to a slot's end) */
            base = value_named(static_cast<int>(random.below(2)));
        size_t bytes =
            112; /* (rounds of 32 behind the first aligned element) */
        if (base[0] == 'v')
            bytes = 256;
        const size_t most = bytes / width;
        if (width == 4 && bounded)
            miss = misses[random.below(misses.size())];
        if (pointer)
            type = "ptr";
        if (pointer && chance(50))
            stay = "ne";
        /* (with no bound the index is a signed one that cannot wrap) */
        if (!pointer && (!bounded || chance(50))) {
            stay = "slt";
            sign = "s";
        }
        const int head = block_make(), work = block_make(),
                  latch = block_make(), after = block_make();
        const int start = next_value++;
        fprintf(out, "  v%d:ptr = ptradd %s, %zu:i64\n", start, base.data(),
                offset);
        const int key = compute("i:and %i, 255", *values);
        if (!bounded || chance(80)) {
            fprintf(out,
                    "  v%d:ptr = ptradd v%d, %zu:i64\n  store.%zu v%d, v%d\n",
                    next_value, start, width * random.below(most), width,
                    next_value, key);
            next_value++;
        }
        Operand bound = {};
        snprintf(bound.data(), bound.size(), "%zu:%s", most, type);
        if (pointer) {
            bound = value_named(next_value);
            fprintf(out, "  v%d:ptr = ptradd v%d, %zu:i64\n", next_value++,
                    start, width * most);
        } else if (chance(50)) { /* (one that is no constant) */
            const Operand any = operand(counter, *values);
            fprintf(out, "  v%d:%s = and %s, %zu:%s\n", next_value, type,
                    any.data(), std::bit_floor(most) - 1, type);
            bound = value_named(next_value++);
        }
        const int i = next_value++;
        if (pointer)
            fprintf(out, "  br b%d(v%d)\nb%d(v%d:ptr):\n", head, start, head,
                    i);
        else
            fprintf(out, "  br b%d(0:%s)\nb%d(v%d:%s):\n", head, type, head, i,
                    type);
        if (bounded) {
            fprintf(out,
                    "  v%d:i32 = icmp.%s v%d, %s\n  brif v%d, b%d, b%d\nb%d:\n",
                    next_value, stay, i, bound.data(), next_value, work, after,
                    work);
            next_value++;
        }
        int at = i;
        if (!pointer) {
            int index = i;
            if (counter == I32) {
                index = next_value++;
                fprintf(out, "  v%d:i64 = ext.4%s v%d\n", index, sign, i);
            }
            if (width > 1) {
                fprintf(out, "  v%d:i64 = mul v%d, %zu:i64\n", next_value,
                        index, width);
                index = next_value++;
            }
            at = next_value++;
            fprintf(out, "  v%d:ptr = ptradd v%d, v%d\n", at, start, index);
        }
        const int element = next_value++, test = next_value++,
                  next = next_value++;
        fprintf(out,
                "  v%d:i32 = load.%zuu v%d\n  v%d:i32 = icmp.%s v%d, v%d\n"
                "  brif v%d, b%d, b%d\nb%d:\n",
                element, width, at, test, miss, element, key, test, latch,
                after, latch);
        if (pointer)
            fprintf(out, "  v%d:ptr = ptradd v%d, %zu:i64\n", next, i, width);
        else
            fprintf(out, "  v%d:%s = add v%d, 1:%s nsw\n", next, type, i, type);
        fprintf(out, "  br b%d(v%d)\nb%d:\n", head, next, after);
        if (!pointer) {
            values->add(counter, i);
            result_store(i, types[counter].size);
            return;
        }
        /* (how far it went: an address is no result) */
        fprintf(out,
                "  v%d:i64 = p2i v%d\n  v%d:i64 = p2i v%d\n"
                "  v%d:i64 = sub v%d, v%d\n",
                next_value, i, next_value + 1, start, next_value + 2,
                next_value, next_value + 1);
        next_value += 3;
        values->add(I64, next_value - 1);
        result_store(next_value - 1, 8);
    }

    /* where the next operation is, behind `value` and the `count` so far: &first or &second, and &end after a few.
       Then a jump to the function's one `ibr` with all three */
    void dispatch(const char *value, const char *count, int first, int goto_)
    {
        const int v = next_value;

        next_value += 6;
        fprintf(out,
                "  v%d:i32 = add %s, 1:i32\n  v%d:i64 = and %s, %d:i64\n"
                "  v%d:i32 = icmp.ne v%d, 0:i64\n"
                "  v%d:ptr = select v%d, &b%d, &b%d\n"
                "  v%d:i32 = icmp.ult v%d, %zu:i32\n"
                "  v%d:ptr = select v%d, v%d, &b%d\n"
                "  br b%d(%s, v%d, v%d)\n",
                v, count, v + 1, value, 1 << random.below(4), v + 2, v + 1,
                v + 3, v + 2, first, first + 1, v + 4, v, 2 + random.below(9),
                v + 5, v + 4, v + 3, first + 2, goto_, value, v, v + 5);
    }

    /* an interpreter of two operations: one tests something, and both its ways go to one block that finds the next.  In
       half of them the first is found there too, and the operations may read what it makes */
    void interpreter(Values *values)
    {
        const int goto_ = block_make(), first = block_make(),
                  second = block_make(), end = block_make(),
                  shared = block_make(), one = block_make(),
                  other = block_make();
        const bool through_shared = chance(50), reads = chance(60);
        const Operand start = operand(I64, *values);
        const int made = next_value, v = made + 3;

        dispatches = true;
        next_value += 12;
        /* made: the shared block's two parameters and what it makes */
        if (through_shared)
            fprintf(out, "  br b%d(%s, 0:i32)\n", shared, start.data());
        else
            dispatch(start.data(), "0:i32", first, goto_);
        fprintf(out, "b%d(v%d:i64, v%d:i32):\n  v%d:i64 = mul v%d, %zu:i64\n",
                shared, made, made + 1, made + 2, made, 3 + random.below(9));
        dispatch(value_named(made).data(), value_named(made + 1).data(), first,
                 goto_);
        fprintf(out,
                "b%d(v%d:i64, v%d:i32, v%d:ptr):\n"
                "  ibr v%d [b%d, b%d, b%d]\n",
                goto_, v, v + 1, v + 2, v + 2, first, second, end);
        Operand read = operand(I64, *values);
        if (through_shared && reads)
            read = value_named(made + 2);
        fprintf(out,
                "b%d addr:\n  v%d:i64 = xor v%d, %s\n"
                "  v%d:i32 = icmp.slt v%d, %s\n  brif v%d, b%d, b%d\n"
                "b%d:\n  v%d:i64 = add v%d, %zu:i64\n"
                "  br b%d(v%d, v%d)\n"
                "b%d:\n  br b%d(v%d, v%d)\n",
                first, v + 3, v, read.data(), v + 4, v + 3,
                operand(I64, *values).data(), v + 4, one, other, one, v + 5,
                v + 3, 1 + random.below(9), shared, v + 5, v + 1, other, shared,
                v + 3, v + 1);
        fprintf(out, "b%d addr:\n  v%d:i64 = lshr v%d, 1:i64\n", second, v + 6,
                v);
        if (chance(50))
            dispatch(value_named(v + 6).data(), value_named(v + 1).data(),
                     first, goto_);
        else
            fprintf(out, "  br b%d(v%d, v%d)\n", shared, v + 6, v + 1);
        fprintf(out, "b%d addr:\n", end);
        values->add(I64, v);
    }

    void statements(int depth, size_t count, Values *values)
    {
        for (size_t k = 0; k < count && budget > 0; k++) {
            const size_t what = random.below(100);
            budget--;
            if (what < 45) {
                const size_t more = 1 + random.below(4);
                for (size_t n = 0; n < more; n++)
                    computation(values);
            } else if (what < 53) {
                load(values);
            } else if (what < 60) {
                store(*values);
            } else if (what < 68) {
                local_access(values);
            } else if (what < 72) {
                stores_beside(values);
            } else if (what < 73) {
                copy(*values);
            } else if (what < 75) {
                if (chance(50))
                    bytes_joined(values);
                else if (chance(60))
                    words_added(values);
                else
                    neighbours_added(values);
            } else if (what < 86 && depth < 4) {
                if (chance(8))
                    assumption(values);
                else
                    branch(depth, values);
            } else if (what < 89 && depth < 4) {
                if (chance(15))
                    switch_of_defaults(values);
                else
                    switch_of_values(depth, values);
            } else if (what < 94 && depth < 3) {
                loop(depth, values);
            } else if (what < 96 && depth < 3) {
                if (!depth && !dispatches && chance(15))
                    interpreter(values);
                else if (!depth && chance(12))
                    wrapping_loop(values);
                else if (chance(25))
                    search_loop(values);
                else if (chance(40))
                    scaled_loop(values);
                else
                    array_loop(values);
            } else if (floats && depth < 3) {
                if (chance(50) && !calls_itself)
                    pair_loop(values);
                else
                    compare_chain(values);
            }
        }
    }

    /* the function once more, at most three deep: its fourth argument counts down */
    void call_itself(int number, const Values &values)
    {
        const int again = block_make(), after = block_make(), v = next_value;
        const Operand passed = operand(I64, values), real = operand(3, values);
        Operand first = value_named(0), second = value_named(1);
        if (chance(30))
            std::swap(first, second);
        next_value += 3;
        fprintf(out, "  v%d:i64 = and v3, 3:i64\n  brif v%d, b%d, b%d\nb%d:\n",
                v, v, again, after, again);
        fprintf(out,
                "  v%d:i64 = sub v%d, 1:i64\n"
                "  v%d:i64 = call @f%d %%s (%s, %s, %s, v%d, %s)\n",
                v + 1, v, v + 2, number, first.data(), second.data(),
                passed.data(), v + 1, real.data());
        if (chance(70))
            fprintf(out, "  ret v%d\n", v + 2);
        else if (chance(50)) /* (these two are no tail calls) */
            fprintf(out, "  ret %s\n", operand(I64, values).data());
        else
            fprintf(out, "  store.8 v0, v%d\n  br b%d\n", v + 2, after);
        fprintf(out, "b%d:\n", after);
    }

    void function(int number)
    {
        constexpr std::array<int, 4> budgets = {4, 8, 16, 32};
        Values values = {};
        budget = budgets[random.below(budgets.size())];
        floats = chance(50);
        vectors = chance(35);
        calls_itself = chance(8);
        fprintf(out, "func @f%d %%s {\n", number);
        for (size_t slot = 0; slot < SLOTS; slot++)
            fprintf(out, "  slot $%zu size %zu align 16\n", slot, SLOT_BYTES);
        for (size_t local = 0; local < LOCALS; local++) {
            local_type[local] = type_any();
            fprintf(out, "  slot $%zu size %zu align 16\n", SLOTS + local,
                    types[local_type[local]].size);
        }
        fputs("b0:\n  v0:ptr = param 0.0\n  v1:ptr = param 1.0\n"
              "  v2:i64 = param 2.0\n  v3:i64 = param 3.0\n"
              "  v4:f64 = param 4.0\n  v5:i32 = trunc v2\n"
              "  v6:i32 = trunc v3\n  v7:f64 = load.8 v0\n",
              out);
        next_value = 8;
        values.add(I64, 2);
        values.add(I64, 3);
        values.add(I32, 5);
        values.add(I32, 6);
        values.add(3, 4);
        values.add(3, 7);
        for (size_t type = 2; type < TYPES; type++) {
            if (type == 3)
                continue;
            for (int pointer = 0; pointer < 2; pointer++) {
                fprintf(out, "  v%d:%s = load.%zu v%d\n", next_value,
                        types[type].name, types[type].lane, pointer);
                values.add(type, next_value++);
            }
        }
        /* every byte is written before it can be read */
        for (size_t slot = 0; slot < SLOTS && !calls_itself; slot++)
            fprintf(out, "  memcpy $%zu, v%zu, %zu:i64\n", slot, slot % 2,
                    SLOT_BYTES);
        for (size_t local = 0; local < LOCALS; local++) {
            const size_t type = local_type[local];
            const Operand value = operand(type, values);
            fprintf(out, "  store.%zu $%zu, %s\n", types[type].lane,
                    SLOTS + local, value.data());
        }
        while (budget > 0)
            statements(0, 4, &values);
        /* what the runs are compared by: two values of each type, and a slot */
        for (size_t type = 0; type < TYPES; type++)
            for (int k = 0; k < 2; k++) {
                const Operand value = operand(type, values);
                const Operand to = value_named(next_value);
                fprintf(out,
                        "  v%d:ptr = ptradd v%d, %zu:i64\n"
                        "  store.%zu %s, %s\n",
                        next_value, k, 256 + 16 * type, types[type].lane,
                        to.data(), value.data());
                next_value++;
            }
        if (calls_itself)
            call_itself(number, values);
        else
            fprintf(out, "  memcpy v0, $%zu, %zu:i64\n", random.below(SLOTS),
                    SLOT_BYTES);

        fprintf(out, "  ret %s\n}\n", operand(I64, values).data());
    }
};

} // namespace

void functions_begin(FILE *out, const char *target)
{
    fprintf(out, "vir 1\ntarget %s\n", target);
    fputs("extern @fabs\nextern @sqrt\nextern @fmin\n"
          "extern @memcpy\nextern @memmove\nextern @memset\n"
          "extern @__memcpy_chk\nextern @__memmove_chk\n"
          "extern @__memset_chk\n"
          "sig %mem = (int, int, int) -> int\n"
          "sig %chk = (int, int, int, int) -> int\n"
          "sig %s = (int, int, int, int, f64) -> int\n"
          "sig %dd = (f64) -> f64\nsig %ddd = (f64, f64) -> f64\n",
          out);
}

void function_write(FILE *out, int number, unsigned long long seed)
{
    Writer writer = {.out = out, .random = {.state = seed}};
    writer.function(number);
}

} // namespace vtest_suite
