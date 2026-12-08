/*
 * gen.h: building VIR directly, the front-end-neutral library of
 * doc/PLAN-cxx-vir.md (CV1).  A front end describes a function in terms of
 * values, places (addresses with a memory type) and labels; the builder
 * writes VIR's builder form (SPEC-vir.md 2) and canonicalises it at the end.
 * It knows VIR's types and the target's signatures, never a front end's
 * AST: the C++ front end (frontend/cplusplus/codegen/) is its first client,
 * the C walker its second (CV9).
 *
 * Blocks: instructions go to the last block VIR has (vir::insn_add), so a
 * label is placed once, in emission order; branches name labels, which
 * finish() maps to blocks.  Locals are slots (VIR's `promote` makes them
 * SSA at -O1 and up: PLAN-cxx-vir.md section 4).
 */
#ifndef VCC_CODEGEN_GEN_H
#define VCC_CODEGEN_GEN_H

#include <stdint.h>

#include "vir/vir.h"

namespace codegen::gen
{

/* a growable array of trivially copyable elements, freed with its owner */
template <class T> class Array
{
  public:
    Array() = default;
    Array(const Array &) = delete;
    Array &operator=(const Array &) = delete;
    ~Array();
    void push(const T &x);
    void clear()
    {
        count = 0;
    }
    uint32_t size() const
    {
        return count;
    }
    T &operator[](uint32_t i)
    {
        return items[i];
    }
    const T &operator[](uint32_t i) const
    {
        return items[i];
    }
    T *data()
    {
        return items;
    }

  private:
    T *items = nullptr;
    uint32_t count = 0, capacity = 0;
};

/* how a scalar is kept in memory and computed with */
enum class Scalar : uint8_t {
    Bool, /* a byte holding 0 or 1, an i32 in a register */
    I8,
    U8,
    I16,
    U16,
    I32,
    U32,
    I64,
    U64,
    F32,
    F64,
    Ptr,
};
uint32_t scalar_size(Scalar s);
bool scalar_is_signed(Scalar s);
bool scalar_is_float(Scalar s);
/* the VIR type a value of s has in a register: i32 up to 4 bytes, else i64,
   f32, f64 or ptr */
vir::Type scalar_type(Scalar s);

/* an SSA value; id 0 is none */
struct Value {
    uint32_t id = 0;
    vir::Type type = vir::Type::Void;
    Value() = default;
    Value(uint32_t value, vir::Type value_type) : id(value), type(value_type)
    {
    }
    explicit operator bool() const
    {
        return id != 0;
    }
};

/* a place in memory: an address and what is there */
struct Place {
    Value address;
    Scalar scalar = Scalar::I64;
    uint32_t align = 1;
    bool is_volatile = false;
};

struct Label {
    uint32_t id = 0;
};

/* a signature (SPEC-vir.md 9) under construction: groups of scalars in
   registers for now; aggregates, memory groups and sret come with CV3 */
class Signature
{
  public:
    /* the result: none, or one scalar */
    void result(Scalar s);
    /* unnamed: an argument passed through a variadic signature's ... */
    void parameter(Scalar s, bool unnamed = false);
    void variadic()
    {
        is_variadic = true;
    }
    /* the words of section 9's layout */
    const uint32_t *words(uint32_t *count);

  private:
    static void group(Array<uint32_t> &out, Scalar s, uint32_t flags);
    Array<uint32_t> argument_words, built;
    uint32_t result_word = 0, groups = 0;
    bool has_result = false, is_variadic = false;
};

/* comparisons: icmp's codes (SPEC-vir.md 7), fcmp's ordered ones */
enum class Compare : uint8_t {
    Eq,
    Ne,
    Lt,
    Le,
    Gt,
    Ge,
};

enum class Binary : uint8_t {
    Add,
    Sub,
    Mul,
    Div,
    Rem,
    And,
    Or,
    Xor,
    Shl,
    Shr,
};

class FunctionBuilder
{
  public:
    /* f is the function VIR's thread context builds into (vir::function_begin);
       symbol is the reference the back end resolves (CODEGEN_REFERENCE_MAKE) */
    FunctionBuilder(vir::Function *f, vir::Target target, uint32_t symbol,
                    Signature &signature);
    FunctionBuilder(const FunctionBuilder &) = delete;
    FunctionBuilder &operator=(const FunctionBuilder &) = delete;

    /* the incoming piece of parameter group g, of a scalar s; every
       parameter is read before any other instruction (SPEC-vir.md 9.3) */
    Value parameter(uint32_t g, Scalar s);
    /* a scalar from its signature piece (an integer in a whole register):
       a parameter's or a call result's */
    Value from_piece(Value v, Scalar s);
    /* the signature piece of a scalar s: an integer extended to 64 bits as
       its type says (clang's signext and zeroext), others as they are;
       return_value and call take pieces, never narrower integers */
    Value to_piece(Value v, Scalar s);

    /* a frame object: its address */
    Value slot(uint64_t size, uint32_t align);
    Value integer(vir::Type t, int64_t value);
    Value floating(vir::Type t, double value);
    Value symbol_address(uint32_t symbol);

    Value load(const Place &p);
    void store(const Place &p, Value v);
    /* size bytes (a constant) from src to dst: the same or disjoint */
    void copy(Value dst, uint32_t dst_align, Value src, uint32_t src_align,
              uint64_t size);
    /* size bytes at dst set to byte */
    void fill(Value dst, uint32_t align, uint8_t byte, uint64_t size);

    /* integer and float arithmetic of a and b, of the same type; signedness
       picks division, remainder and right shift, no_signed_wrap flags signed
       integer arithmetic (C++'s undefined overflow) */
    Value binary(Binary op, Value a, Value b, bool is_signed,
                 bool no_signed_wrap);
    Value negate(Value a);
    /* the address bytes (an i64) past p, and the same for a constant */
    Value offset(Value p, Value bytes);
    Value offset(Value p, int64_t bytes);
    /* a - b in bytes, an i64 */
    Value difference(Value a, Value b);
    /* an i32 0 or 1 */
    Value compare(Compare c, Value a, Value b, bool is_signed);
    /* the value of a as type to (from's signedness extends) */
    Value convert(Value a, Scalar from, Scalar to);

    /* control: a label placed falls through from the open block */
    Label label();
    void place(Label l);
    void branch(Label to);
    void branch_if(Value condition, Label if_true, Label if_false);
    /* v is the result's piece (to_piece) */
    void return_value(Value v);
    void return_void();
    /* control does not reach here (undefined behaviour, a noreturn call) */
    void trap();
    /* whether code emitted now is unreachable (the block has ended) */
    bool is_terminated() const
    {
        return terminated;
    }

    /* a direct call of symbol with signature, arguments as pieces (to_piece);
       the result scalar's value */
    Value call(uint32_t symbol, Signature &signature, const Value *arguments,
               uint32_t count, Scalar result, bool has_result);

    /* the labels to blocks, then VIR's canonical form; false: a limit of VIR
       (SPEC-vir.md 18) or a label branched to but never placed */
    bool finish();

  private:
    void open_block();
    uint32_t insn(vir::Op op, vir::Type t, uint32_t flags, uint32_t a,
                  uint32_t b, uint32_t c);
    void terminate(uint32_t i);
    uint16_t memory_flags(const Place &p) const;

    vir::Function *f;
    Array<uint32_t> label_blocks; /* label id - 1 -> block + 1 (0: unplaced) */
    Array<uint32_t> terminators;  /* branch instructions to remap */
    Array<uint32_t> argument_words; /* scratch for call and br extras */
    bool terminated = false;
};

/* the functions a front end built while its analysis was alive, kept until
   the code generator compiles their symbols (a copy each, vir::function_save) */
class PrebuiltFunctions
{
  public:
    /* one per translation unit, freed by destroy */
    static PrebuiltFunctions *create(vir::Target target);
    static void destroy(PrebuiltFunctions *p);
    /* f, built for the front end's symbol s, replaces s's body */
    void add(uint32_t s, const vir::Function *f);
    /* loads s's function into f (the thread's context); false: none */
    bool load(uint32_t s, vir::Function *f) const;
    vir::Target target() const
    {
        return unit.target;
    }

  private:
    vir::Unit unit;
    Array<uint32_t> by_symbol; /* symbol -> function + 1 */
};

} // namespace codegen::gen

#endif
