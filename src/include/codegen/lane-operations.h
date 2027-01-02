/*
 * lane-operations.h: the operators of vector types (GNU's vector_size,
 * clang's ext_vector_type) as whole-register instructions, for the front
 * ends that build VIR through gen.h (SPEC-vir.md 7.5): x86-64's,
 * WebAssembly's simd128 and arm64's.
 *
 * An operation is planned before anything is built: one that returns false
 * has built nothing, and the caller goes lane by lane.  A vector wider than
 * the function's registers goes in parts as wide as they are.
 */
#ifndef VCC_CODEGEN_LANE_OPERATIONS_H
#define VCC_CODEGEN_LANE_OPERATIONS_H

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>

#include "codegen/gen.h"
#include "codegen/x86-stencil.h"
#include "frontend/wasm-builtins.h"

namespace codegen::gen
{

/* a vector operand: an object in memory, or one scalar in every lane */
struct LaneOperand {
    Value address;
    uint32_t align = 1;
    Value every; /* id 0: none, the object at address */
    Value
        register_value; /* id 0: none; a shift's count, as the instruction reads it */
};

/* the alignment `offset` bytes behind one of `align` */
constexpr uint32_t align_at(uint32_t align, uint64_t offset)
{
    if (!offset)
        return align;
    return std::min(align, uint32_t{1} << std::countr_zero(offset));
}

/* where the constant vectors of an operation go: the unit's read-only data */
class LaneTables
{
  protected:
    ~LaneTables() = default;

  public:
    /* the reference of a private constant holding these words, 64-byte
       aligned; equal ones share it */
    virtual uint32_t constant_words(const uint32_t *words, uint32_t count) = 0;
};

class LaneOperations
{
  protected:
    ~LaneOperations() = default;

  public:
    /* out = x o y, count lanes of s; a shift's count lanes are as wide as
       s, or one scalar for every lane */
    virtual bool binary(const LaneOperand &out, Binary o, Scalar s,
                        uint64_t count, const LaneOperand &x,
                        const LaneOperand &y) = 0;
    /* out's lanes, integers as wide as s, all ones where x c y, else zero */
    virtual bool compare(const LaneOperand &out, Compare c, Scalar s,
                         uint64_t count, const LaneOperand &x,
                         const LaneOperand &y) = 0;
    virtual bool negate(const LaneOperand &out, Scalar s, uint64_t count,
                        const LaneOperand &x) = 0;
    virtual bool complement(const LaneOperand &out, Scalar s, uint64_t count,
                            const LaneOperand &x) = 0;
    /* the scalar v, an s, in every lane */
    virtual bool splat(const LaneOperand &out, Scalar s, uint64_t count,
                       Value v) = 0;
    /* the lesser or the greater of each pair of integer lanes */
    virtual bool least(const LaneOperand &out, Scalar s, uint64_t count,
                       const LaneOperand &x, const LaneOperand &y) = 0;
    virtual bool greatest(const LaneOperand &out, Scalar s, uint64_t count,
                          const LaneOperand &x, const LaneOperand &y) = 0;
    virtual bool magnitude(const LaneOperand &out, Scalar s, uint64_t count,
                           const LaneOperand &x) = 0;
    /* x + y or x - y, each lane's result the nearest its type has */
    virtual bool saturated(const LaneOperand & /*out*/, bool /*subtract*/,
                           Scalar /*s*/, uint64_t /*count*/,
                           const LaneOperand & /*x*/, const LaneOperand & /*y*/)
    {
        return false;
    }
    /* the bits set in each lane */
    virtual bool population(const LaneOperand & /*out*/, Scalar /*s*/,
                            uint64_t /*count*/, const LaneOperand & /*x*/)
    {
        return false;
    }
    /* size bytes of x, a vector's */
    virtual bool copy(const LaneOperand &out, const LaneOperand &x,
                      uint64_t size) = 0;
    /* each lane of x, a from, converted to a to */
    virtual bool convert(const LaneOperand &out, Scalar to, uint64_t count,
                         const LaneOperand &x, Scalar from) = 0;
    static constexpr uint32_t SHUFFLE_LANES_MAX = 64;
    /* out's count lanes of lane_bytes each, lane k the lane from[k] of x and
       y one after the other, which are operand_bytes each; negative: any.
       All is read before any is written: out may be x's or y's object */
    virtual bool shuffle(const LaneOperand &out, uint32_t lane_bytes,
                         uint32_t count, const int32_t *from,
                         const LaneOperand &x, const LaneOperand &y,
                         uint64_t operand_bytes) = 0;
};

class X64LaneOperations final : public LaneOperations
{
  public:
    /* bytes: the function's widest vector register; integer_bytes: the
       widest its integer instructions work on; 0: no vectors; byte_shuffle:
       pshufb is there; divides_later: the passes run, which make a product
       of a division once its divisor is a constant (lane-division) */
    X64LaneOperations(FunctionBuilder &builder, LaneTables &tables,
                      uint32_t bytes, uint32_t integer_bytes, bool byte_shuffle,
                      bool divides_later)
        : b(builder), tables(tables), float_bytes(bytes),
          integer_bytes(integer_bytes), byte_shuffle(byte_shuffle),
          divides_later(divides_later)
    {
    }

    bool binary(const LaneOperand &out, Binary o, Scalar s, uint64_t count,
                const LaneOperand &x, const LaneOperand &y) override;
    bool compare(const LaneOperand &out, Compare c, Scalar s, uint64_t count,
                 const LaneOperand &x, const LaneOperand &y) override;
    bool negate(const LaneOperand &out, Scalar s, uint64_t count,
                const LaneOperand &x) override;
    bool complement(const LaneOperand &out, Scalar s, uint64_t count,
                    const LaneOperand &x) override;
    bool splat(const LaneOperand &out, Scalar s, uint64_t count,
               Value v) override;
    bool least(const LaneOperand &out, Scalar s, uint64_t count,
               const LaneOperand &x, const LaneOperand &y) override;
    bool greatest(const LaneOperand &out, Scalar s, uint64_t count,
                  const LaneOperand &x, const LaneOperand &y) override;
    bool magnitude(const LaneOperand &out, Scalar s, uint64_t count,
                   const LaneOperand &x) override;
    bool copy(const LaneOperand &out, const LaneOperand &x,
              uint64_t size) override;
    bool convert(const LaneOperand &out, Scalar to, uint64_t count,
                 const LaneOperand &x, Scalar from) override;
    bool shuffle(const LaneOperand &out, uint32_t lane_bytes, uint32_t count,
                 const int32_t *from, const LaneOperand &x,
                 const LaneOperand &y, uint64_t operand_bytes) override;

  private:
    /* how a pair of registers becomes the result */
    struct Plan {
        uint32_t code = 0;
        bool swapped = false;  /* the operands trade places */
        bool inverted = false; /* the result's complement */
        bool biased = false;   /* the operands' sign bits flipped first */
        /* the result is whether code's equals the first operand */
        bool equals_first = false;
        uint32_t equal_code = 0;
    };
    /* one instruction of a conversion */
    struct Step {
        enum class Kind : uint8_t {
            Convert,   /* code, to a register of type */
            Mask,      /* and with bits in every 64-bit lane */
            PackFours, /* the pack's 128-bit halves gathered, the low half */
        };
        Kind kind = Kind::Convert;
        uint32_t code = 0;
        vir::Type type = vir::Type::Void;
        uint64_t bits = 0;
    };
    struct Steps {
        std::array<Step, 8> items;
        uint32_t count = 0;
        uint32_t bytes = 0; /* of the value the steps so far make */
    };

    /* a shuffle: where each byte of the result comes from (x's then y's
       bytes, negative: any), in parts of one register */
    struct ShufflePart {
        enum class Kind : uint8_t {
            Any,     /* nothing reads it */
            Run,     /* bytes in a row: a load */
            InLane,  /* the same shuffle in each 128-bit half */
            Permute, /* one or two registers' dwords by a table */
        };
        Kind kind = Kind::Any;
        /* where the two registers it reads begin */
        std::array<uint64_t, 2> at = {};
        uint32_t registers = 1;
        X86Shuffle in_lane;
        std::array<uint32_t, 16> table = {};
    };
    struct ShuffleSource {
        std::array<int32_t, 8 * SHUFFLE_LANES_MAX> bytes = {};
        uint64_t size = 0, operand_bytes = 0;
    };
    static bool plan_run(const ShuffleSource &s, uint64_t at, uint32_t bytes,
                         ShufflePart &part);
    static bool plan_in_lane(const ShuffleSource &s, uint64_t at,
                             uint32_t bytes, ShufflePart &part);
    static bool plan_permute(const ShuffleSource &s, uint64_t at,
                             uint32_t bytes, ShufflePart &part);
    using ShuffleParts = std::array<ShufflePart, 8 * SHUFFLE_LANES_MAX / 16>;
    static uint32_t plan_parts(const ShuffleSource &s, uint32_t bytes,
                               ShufflePart::Kind most, ShuffleParts &parts);
    Value shuffled(const ShufflePart &part, const LaneOperand &x,
                   const LaneOperand &y, uint64_t operand_bytes,
                   uint32_t bytes);
    /* up to 16 bytes of a shuffle, of at most two places in x and y */
    struct HalfShuffle {
        enum class Kind : uint8_t {
            Any,
            Run,    /* bytes in a row: a load */
            Lanes,  /* one instruction */
            Spread, /* each byte or word twice (spread), then one instruction */
            Table,  /* pshufb, of each place */
        };
        Kind kind = Kind::Any;
        uint32_t bytes = 0; /* of the result */
        std::array<uint64_t, 2> at = {};
        uint32_t places = 0;
        X86Shuffle lanes;
        uint32_t spread = 0;
        /* the result's bytes in the two registers' 32, negative: any */
        std::array<int, 16> map = {};
    };
    bool plan_half(const ShuffleSource &s, uint64_t at,
                   HalfShuffle &half) const;
    static bool plan_spread(HalfShuffle &half);
    bool shuffle_by_halves(const LaneOperand &out, const ShuffleSource &s,
                           const LaneOperand &x, const LaneOperand &y);
    Value half_shuffled(const HalfShuffle &half, const LaneOperand &x,
                        const LaneOperand &y, uint64_t operand_bytes);
    Value lanes_shuffled(const X86Shuffle &s, std::array<Value, 2> v,
                         vir::Type type);
    uint32_t part_bytes(uint64_t size, uint32_t widest) const;
    bool apply(const LaneOperand &out, Scalar s, uint64_t count,
               const LaneOperand &x, const LaneOperand &y, uint32_t bytes,
               const Plan &plan);
    bool bitwise(const LaneOperand &out, Scalar s, uint64_t count,
                 const LaneOperand &x, const char *mnemonic, uint64_t pattern);
    bool chosen(const LaneOperand &out, bool larger, Scalar s, uint64_t count,
                const LaneOperand &x, const LaneOperand &y);
    bool divide(const LaneOperand &out, Binary o, Scalar s, uint64_t count,
                const LaneOperand &x, uint64_t divisor);
    bool divide_words(const LaneOperand &out, uint64_t size,
                      const LaneOperand &x, const LaneOperand &y);
    Value joined(Value low, Value high, uint32_t bytes);
    bool plan_compare(Compare c, Scalar s, uint32_t bytes, Plan &plan) const;
    bool plan_shift(Binary o, Scalar s, uint32_t bytes, Plan &plan) const;
    bool add_step(Steps &steps, const char *mnemonic, uint32_t bytes) const;
    bool resize(Steps &steps, uint32_t lanes, uint32_t from, uint32_t to,
                bool is_signed) const;
    bool pack_fours(Steps &steps, const char *mnemonic, uint32_t bytes) const;
    bool plan_convert(Steps &steps, uint32_t lanes, Scalar from,
                      Scalar to) const;
    Value run(const Steps &steps, Value v);
    /* the lanes of up to 64 bytes in registers of 16 */
    struct Row {
        std::array<Value, 4> items = {};
        uint32_t count = 0;
    };
    bool convert_whole(const LaneOperand &out, Scalar to, uint64_t count,
                       const LaneOperand &x, Scalar from);
    bool convert_by_halves(const LaneOperand &out, Scalar to, uint64_t count,
                           const LaneOperand &x, Scalar from);
    void widen(Row &row, uint32_t lanes, uint32_t from, bool is_signed);
    void cut(Row &row, uint32_t from, uint32_t to, bool is_signed);
    void pack(Row &row, uint32_t from, bool is_signed);
    Value to_float(Value v, bool is_signed);
    Value from_float(Value v, bool is_signed);
    /* a o b, both 16 bytes, by the instruction of this name */
    Value both(const char *mnemonic, Value x, Value y);
    /* v shifted by a constant count */
    Value shifted(const char *mnemonic, Value v, uint32_t bits);
    Value load_part(const LaneOperand &x, uint64_t at, uint32_t bytes);
    void store_part(const LaneOperand &out, uint64_t at, Value v,
                    uint32_t bytes);
    Value every_lane(Value v, Scalar s, uint32_t bytes);
    Value pattern_lanes(uint64_t pattern, uint32_t bytes);

    FunctionBuilder &b;
    LaneTables &tables;
    uint32_t float_bytes, integer_bytes;
    bool byte_shuffle, divides_later;
};

/* WebAssembly's simd128 (arch/wasm/codegen/lane-operations.cpp): a vector of
   any multiple of 16 bytes in parts, or of 8 or 4 */
/* ... in registers of 16 bytes, by the instructions that a target names.  The
   names are WebAssembly's, whose table has one for each */
class RegisterLaneOperations : public LaneOperations
{
  protected:
    explicit RegisterLaneOperations(FunctionBuilder &builder) : b(builder)
    {
    }
    ~RegisterLaneOperations() = default;

  public:
    bool binary(const LaneOperand &out, Binary o, Scalar s, uint64_t count,
                const LaneOperand &x, const LaneOperand &y) override;
    bool compare(const LaneOperand &out, Compare c, Scalar s, uint64_t count,
                 const LaneOperand &x, const LaneOperand &y) override;
    bool negate(const LaneOperand &out, Scalar s, uint64_t count,
                const LaneOperand &x) override;
    bool complement(const LaneOperand &out, Scalar s, uint64_t count,
                    const LaneOperand &x) override;
    bool splat(const LaneOperand &out, Scalar s, uint64_t count,
               Value v) override;
    bool least(const LaneOperand &out, Scalar s, uint64_t count,
               const LaneOperand &x, const LaneOperand &y) override;
    bool greatest(const LaneOperand &out, Scalar s, uint64_t count,
                  const LaneOperand &x, const LaneOperand &y) override;
    bool magnitude(const LaneOperand &out, Scalar s, uint64_t count,
                   const LaneOperand &x) override;
    bool saturated(const LaneOperand &out, bool subtract, Scalar s,
                   uint64_t count, const LaneOperand &x,
                   const LaneOperand &y) override;
    bool population(const LaneOperand &out, Scalar s, uint64_t count,
                    const LaneOperand &x) override;
    bool copy(const LaneOperand &out, const LaneOperand &x,
              uint64_t size) override;
    bool convert(const LaneOperand &out, Scalar to, uint64_t count,
                 const LaneOperand &x, Scalar from) override;
    bool shuffle(const LaneOperand &out, uint32_t lane_bytes, uint32_t count,
                 const int32_t *from, const LaneOperand &x,
                 const LaneOperand &y, uint64_t operand_bytes) override;

  protected:
    /* the instruction `shape`.`operation` of x and y (once x for one of one
       operand), giving a type.  `bytes`: how many of the register's are the
       operands'; the others are zero or the same lanes again */
    virtual Value instruction(const char *shape, const char *operation, Value x,
                              Value y, vir::Type type = vir::Type::I64x2,
                              uint32_t bytes = 16) = 0;
    /* what not every target has: a product of bytes, a shift by the counts in
       another vector's lanes, an unsigned order of i64x2, floats' min and max
       that choose the number beside a NaN, and saturated sums of 4 and 8
       bytes */
    virtual bool multiplies_bytes() const
    {
        return false;
    }
    virtual bool shifts_by_lanes() const
    {
        return false;
    }
    virtual bool orders_unsigned_words() const
    {
        return false;
    }
    virtual bool chooses_numbers() const
    {
        return false;
    }
    virtual bool saturates_words() const
    {
        return false;
    }
    /* load_part's register has an operand of 4 or 8 bytes again and again, not
       once with zeros above */
    virtual bool repeats_short_operands() const
    {
        return true;
    }
    virtual Value load_part(const LaneOperand &x, uint64_t at, uint32_t bytes);
    virtual void store_part(const LaneOperand &out, uint64_t at, Value v,
                            uint32_t bytes);
    Value every_lane(Value v, Scalar s);

    FunctionBuilder &b;

  private:
    Value operand(const LaneOperand &x, Scalar s, uint64_t at, uint32_t bytes);
    /* a o b, or o of x alone, part by part */
    bool apply(const LaneOperand &out, const char *operation, Scalar s,
               uint64_t count, const LaneOperand &x, const LaneOperand *y);
    bool chosen(const LaneOperand &out, bool larger, Scalar s, uint64_t count,
                const LaneOperand &x, const LaneOperand &y);
    Value multiply_bytes(Value x, Value y);
    /* x's lanes of `from` bytes twice as wide, or half: the low half of
       them or the high one */
    Value widened(Value x, uint32_t from, bool is_signed, bool high);
    Value cut(Value x, Value y, uint32_t from);
    Value byte_shuffle(Value x, Value y, const std::array<uint8_t, 16> &from);
};

class WasmLaneOperations final : public RegisterLaneOperations
{
  public:
    explicit WasmLaneOperations(FunctionBuilder &builder)
        : RegisterLaneOperations(builder)
    {
    }
    /* the null __externref_t */
    Value null_reference();
    /* a call of one of clang's __builtin_wasm_ functions on its arguments, a
       vector's as an i64x2 value; `bytes` are a shuffle's constants.  A
       vector it returns is an i64x2 value too */
    Value builtin(const frontend::WasmBuiltin &row, const Value *arguments,
                  uint32_t count, const std::array<uint8_t, 16> &bytes);

  private:
    Value instruction(const char *shape, const char *operation, Value x,
                      Value y, vir::Type type = vir::Type::I64x2,
                      uint32_t bytes = 16) override;
};

/* arm64's: VIR's own operations on vectors where it has them, else
   vir::Op::Neon */
class Arm64LaneOperations final : public RegisterLaneOperations
{
  public:
    explicit Arm64LaneOperations(FunctionBuilder &builder)
        : RegisterLaneOperations(builder)
    {
    }

  private:
    Value instruction(const char *shape, const char *operation, Value x,
                      Value y, vir::Type type = vir::Type::I64x2,
                      uint32_t bytes = 16) override;
    bool multiplies_bytes() const override
    {
        return true;
    }
    bool shifts_by_lanes() const override
    {
        return true;
    }
    bool orders_unsigned_words() const override
    {
        return true;
    }
    bool chooses_numbers() const override
    {
        return true;
    }
    bool saturates_words() const override
    {
        return true;
    }
    bool repeats_short_operands() const override
    {
        return false;
    }
    Value load_part(const LaneOperand &x, uint64_t at, uint32_t bytes) override;
    void store_part(const LaneOperand &out, uint64_t at, Value v,
                    uint32_t bytes) override;
    Value shifted(uint32_t scale, Value x, Value count, bool left,
                  bool is_signed);
    Value multiply_words(Value x, Value y);
};

} // namespace codegen::gen

#endif
