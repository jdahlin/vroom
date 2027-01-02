/*
 * builtin-code.h: the code of the builtins that are operations of their own, for every front end: the bits of an
 * integer, arithmetic that says whether it overflowed, the classes of floating-point numbers, alignments; and those
 * of integers of 128 bits (gen/builtin-code.cpp).
 */
#ifndef VCC_CODEGEN_BUILTIN_CODE_H
#define VCC_CODEGEN_BUILTIN_CODE_H

#include <array>

/* (read before gen.h imports vir, which has it too) */
#include "common/span.h"

#include "codegen/gen.h"

namespace codegen::gen
{

/* a builtin's operand, evaluated */
struct BuiltinOperand {
    Value value;
    Scalar scalar = Scalar::I32;
    /* of a _BitInt its scalar holds, its width: the bits above are padding;
       0: the scalar's */
    uint32_t width = 0;
};

enum class BitOperation : uint8_t {
    Popcount,
    Parity,
    /* the zeros above the highest one, below the lowest; of zero no value */
    Clz,
    Ctz,
    /* ... of zero the width */
    ClzOrWidth,
    CtzOrWidth,
    /* one more than the index of the lowest one, 0 for none */
    Ffs,
    /* the bits after the sign that are the same as it */
    Clrsb,
    Bswap,
    Bitreverse,
};

enum class NumberClass : uint8_t {
    Nan,
    Infinite,
    Finite,
    Normal,
    Subnormal,
    Zero,
    Signaling,
    /* 1 of an infinity, -1 of a negative one */
    InfiniteSign,
    /* the sign's bit is set, a NaN's too */
    Negative,
    /* one of `classes` */
    OneOf,
};

enum class Alignment : uint8_t { Is, Up, Down };

/* [basic.fundamental]/12's formats, by their bits: IEC 60559's binary32 and
   binary64 */
struct FloatingFormat {
    vir::Type type = vir::Type::I64;
    uint64_t sign = uint64_t{1} << 63;
    uint64_t infinity = 0x7ff0000000000000;
    uint64_t quiet = uint64_t{1} << 51;
    uint64_t least_normal = uint64_t{1} << 52;
};
FloatingFormat floating_format(Scalar of);

class BuiltinCode
{
  public:
    BuiltinCode(FunctionBuilder &builder, vir::Target target)
        : b(builder), x86(target == vir::Target::X8664linux)
    {
    }

    /* the bit counts, swaps and rotations of one integer, as `to` */
    Value bits(BitOperation id, BuiltinOperand of, Scalar to);
    /* bits() of zero is `of_zero` instead */
    Value bits_or(BitOperation id, BuiltinOperand of, Value of_zero, Scalar to);
    Value rotate(BuiltinOperand of, BuiltinOperand count, bool right);
    /* x o y in infinite precision stored at `at`, an object of `to`;
       whether it does not fit (a Bool) */
    Value overflow(Binary o, BuiltinOperand x, BuiltinOperand y, Value at,
                   Scalar to);
    /* x + y + carry, or x - y - carry (unsigned, of one type), and the
       carry out stored at `at` */
    Value carry(bool subtract, BuiltinOperand x, Value y, Value carried,
                Value at);
    /* the classifications of a float or double, an int; `classes`: LLVM's, as
       __builtin_isfpclass's mask has them, of OneOf */
    Value classification(NumberClass which, BuiltinOperand of,
                         uint64_t classes = 0);
    /* __builtin_fpclassify's, of five answers */
    Value classify(const std::array<Value, 5> &answers, BuiltinOperand of);
    Value copy_sign(BuiltinOperand x, BuiltinOperand sign);
    Value less_or_greater(Value x, Value y);
    Value unordered(Value x, Value y);
    Value alignment(Alignment how, BuiltinOperand of, BuiltinOperand boundary);

  private:
    Value word(uint64_t value);
    Value op(Binary o, Value x, Value y);
    /* whether x c y, an i64 0 or 1 */
    Value test(Compare c, Value x, Value y);
    Value chosen(Value condition, Value yes, Value no);
    Value count_zeros(vir::Op bit, Value of);

    FunctionBuilder &b;
    bool x86;
};

/* an integer of 128 bits, extended as its type's signedness says */
struct WordPair {
    Value low;
    Value high;
};

/* operations of 128 bits on words in values */
class TwoWords
{
  public:
    TwoWords(FunctionBuilder &builder, vir::Target target)
        : b(builder), code(builder, target)
    {
    }

    Value word(uint64_t value)
    {
        return b.integer(vir::Type::I64, static_cast<int64_t>(value));
    }
    Value op(Binary o, Value x, Value y)
    {
        return b.binary(o, x, y, false, false);
    }
    /* whether x c y, an i64 0 or 1 */
    Value test(Compare c, Value x, Value y);
    Value nonzero(Value x)
    {
        return test(Compare::Ne, x, word(0));
    }
    /* `yes` where `condition`, an i64 0 or 1, else `no` */
    Value chosen(Value condition, Value yes, Value no);
    Value inverted(Value x)
    {
        return op(Binary::Xor, x, word(~uint64_t{0}));
    }
    /* a word counted, swapped or turned, an i64 */
    Value of_word(BitOperation id, Value x);
    Value ones(WordPair x);
    /* the zeros above the highest one, 128 of zero */
    Value leading(WordPair x);
    Value trailing(WordPair x);
    /* a count modulo `width`, below 128: a negative one turns the other
       way */
    Value residue(WordPair count, bool is_signed, uint32_t width);
    /* x >> n, n below 64 */
    WordPair shifted_down(WordPair x, uint32_t n);
    WordPair add(WordPair x, WordPair y);
    WordPair subtract(WordPair x, WordPair y);
    WordPair negated_where(WordPair x, Value condition);
    /* whether x < y, unsigned */
    Value below(WordPair x, WordPair y);

    /* an operand and how its high word is read */
    struct Operand {
        WordPair words;
        bool is_signed = false;
    };
    /* x + y, x - y or x * y in infinite precision, whose low 128 bits are
       `made`: whether a type of `width` bits does not hold it, an i64 */
    Value overflow(Binary o, Operand x, Operand y, uint32_t width,
                   bool is_signed, WordPair &made);

  private:
    /* a result in infinite precision: `carried` where its magnitude is past
       bit 127 */
    struct Exact {
        Value sign;
        Value carried;
        WordPair magnitude;
    };
    Exact exact_product(WordPair left, WordPair right,
                        std::array<Value, 2> negative);
    Exact exact_sum(bool subtracts, WordPair left, WordPair right,
                    std::array<Value, 2> negative);
    WordPair constant(uint64_t low, uint64_t high)
    {
        return {.low = word(low), .high = word(high)};
    }

    FunctionBuilder &b;
    BuiltinCode code;
};

} // namespace codegen::gen

#endif
