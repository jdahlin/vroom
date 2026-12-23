/*
 * lane-operations.h: the operators of vector types (GNU's vector_size,
 * clang's ext_vector_type) as whole-register instructions on x86-64, for the
 * front ends that build VIR through gen.h (SPEC-vir.md 7.5).
 *
 * An operation is planned before anything is built: one that returns false
 * has built nothing, and the caller goes lane by lane.  A vector wider than
 * the function's registers goes in parts as wide as they are.
 */
#ifndef VCC_CODEGEN_LANE_OPERATIONS_H
#define VCC_CODEGEN_LANE_OPERATIONS_H

#include <array>
#include <cstdint>

#include "codegen/gen.h"

namespace codegen::gen
{

/* a vector operand: an object in memory, or one scalar in every lane */
struct LaneOperand {
    Value address;
    uint32_t align = 1;
    Value every; /* id 0: none, the object at address */
};

class LaneOperations
{
  public:
    /* bytes: the function's widest vector register; integer_bytes: the
       widest its integer instructions work on; 0: no vectors */
    LaneOperations(FunctionBuilder &builder, uint32_t bytes,
                   uint32_t integer_bytes)
        : b(builder), float_bytes(bytes), integer_bytes(integer_bytes)
    {
    }

    /* out = x o y, count lanes of s; a shift's count lanes are as wide as
       s, or one scalar for every lane */
    bool binary(const LaneOperand &out, Binary o, Scalar s, uint64_t count,
                const LaneOperand &x, const LaneOperand &y);
    /* out's lanes, integers as wide as s, all ones where x c y, else zero */
    bool compare(const LaneOperand &out, Compare c, Scalar s, uint64_t count,
                 const LaneOperand &x, const LaneOperand &y);
    bool negate(const LaneOperand &out, Scalar s, uint64_t count,
                const LaneOperand &x);
    bool complement(const LaneOperand &out, Scalar s, uint64_t count,
                    const LaneOperand &x);
    /* the scalar v, an s, in every lane */
    bool splat(const LaneOperand &out, Scalar s, uint64_t count, Value v);
    /* the lesser or the greater of each pair of integer lanes */
    bool least(const LaneOperand &out, Scalar s, uint64_t count,
               const LaneOperand &x, const LaneOperand &y);
    bool greatest(const LaneOperand &out, Scalar s, uint64_t count,
                  const LaneOperand &x, const LaneOperand &y);
    bool magnitude(const LaneOperand &out, Scalar s, uint64_t count,
                   const LaneOperand &x);
    /* size bytes of x, a vector's */
    bool copy(const LaneOperand &out, const LaneOperand &x, uint64_t size);
    /* each lane of x, a from, converted to a to */
    bool convert(const LaneOperand &out, Scalar to, uint64_t count,
                 const LaneOperand &x, Scalar from);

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
    Value joined(Value low, Value high, uint32_t bytes);
    bool plan_compare(Compare c, Scalar s, uint32_t bytes, Plan &plan) const;
    bool plan_shift(Binary o, Scalar s, uint32_t bytes, Plan &plan) const;
    bool add_step(Steps &steps, const char *mnemonic, uint32_t bytes) const;
    bool resize(Steps &steps, uint32_t lanes, uint32_t from, uint32_t to,
                bool is_signed) const;
    bool plan_convert(Steps &steps, uint32_t lanes, Scalar from,
                      Scalar to) const;
    Value run(const Steps &steps, Value v);
    Value load_part(const LaneOperand &x, uint64_t at, uint32_t bytes);
    void store_part(const LaneOperand &out, uint64_t at, Value v,
                    uint32_t bytes);
    Value every_lane(Value v, Scalar s, uint32_t bytes);
    Value pattern_lanes(uint64_t pattern, uint32_t bytes);

    FunctionBuilder &b;
    uint32_t float_bytes, integer_bytes;
};

} // namespace codegen::gen

#endif
