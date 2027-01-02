/*
 * builtin-call.h: a call of a builtin that is a processor's instruction, as the code of those builtins asks for it
 * (x86-builtins.h, WasmLaneOperations::call): each front end has its own.
 */
#ifndef VCC_CODEGEN_BUILTIN_CALL_H
#define VCC_CODEGEN_BUILTIN_CALL_H

#include <cstdint>
#include <optional>

#include "codegen/gen.h"

namespace codegen::gen
{

/* a call of a processor's builtin as its front end has it.  An operand is evaluated where it is asked for, which is
   once */
class BuiltinCall
{
  protected:
    ~BuiltinCall() = default;

  public:
    struct Shape {
        enum class Kind : uint8_t {
            Void,
            Scalar,
            /* a _Float16, or a __bf16 */
            Half,
            Vector,
        };
        Kind kind = Kind::Void;
        Scalar scalar = Scalar::I32;
        uint64_t size = 0;
        uint32_t align = 1;

        bool is_scalar() const
        {
            return kind == Kind::Scalar;
        }
        bool is_vector() const
        {
            return kind == Kind::Vector;
        }
        /* in 16 bytes each, as a stencil's block has it */
        uint64_t block_bytes() const
        {
            return (size + 15) & ~uint64_t{15};
        }
    };
    uint32_t count() const
    {
        return operands;
    }
    virtual Shape shape(uint32_t i) const = 0;
    virtual Shape result() const = 0;
    virtual std::optional<int64_t> constant(uint32_t i) = 0;
    /* a scalar, or the address of the object that has it */
    virtual Value value(uint32_t i) = 0;
    virtual void discard(uint32_t i) = 0;
    /* where a result that is an object is made: after the operands are evaluated */
    virtual Value destination() = 0;

  protected:
    explicit BuiltinCall(uint32_t count) : operands(count)
    {
    }

  private:
    uint32_t operands;
};

} // namespace codegen::gen

#endif
