/*
 * gen.h: the library that every front end builds VIR with.
 * A front end describes a function in terms of
 * values, places (addresses with a memory type) and labels; the builder
 * writes VIR's builder form (SPEC-vir.md 2) and canonicalises it at the end.
 * It knows VIR's types and the target's signatures, never a front end's
 * AST: its clients are frontend/cplusplus/c/lower/, frontend/cplusplus/sema/lower/
 * and frontend/rust/.
 *
 * Blocks: instructions go to the last block VIR has (vir::insn_add), so a
 * label is placed once, in emission order; branches name labels, which
 * finish() maps to blocks.  Locals are slots (VIR's `promote` makes them
 * SSA at -O1 and up).
 */
#ifndef VCC_CODEGEN_GEN_H
#define VCC_CODEGEN_GEN_H

#include <array>
#include <atomic>
#include <optional>
#include <stdint.h>

#include "common/vector.h"
#include "vir/module.h"

namespace common
{
struct RecordReader;
struct RecordWriter;
} // namespace common

namespace cc
{
struct Unit;
} // namespace cc

namespace codegen::gen
{

/* coroutine-frame.cpp: FunctionBuilder::frame_in, and vir::canon */
bool frame_conversion(vir::Function *f, uint64_t header,
                      const common::vector<uint32_t> &on_stack,
                      uint64_t *frame_size);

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
    Externref, /* WebAssembly's, in its local alone */
};
uint32_t scalar_size(Scalar s);
bool scalar_is_signed(Scalar s);
bool scalar_is_float(Scalar s);
/* the VIR type a value of s has in a register: i32 up to 4 bytes, else i64,
   f32, f64 or ptr */
vir::Type scalar_type(Scalar s);

/* an SSA value; id 0 is none */
using Value = vir::TypedValue;

/* the alias tag of an access (SPEC-vir.md 7.2): two of different tags but
   Anything never touch the same bytes; the numbers mean nothing else */
enum class AliasTag : uint8_t {
    Anything,
    Bool,
    Short,
    Int,
    Long,
    LongLong,
    Float,
    Double,
    LongDouble,
    Pointer,
    /* C's alone: C++ has Anything for them */
    Int128,
    Bfloat16,
    Float16,
    Float128,
};

/* a place in memory: an address and what is there */
/* what an atomic access orders besides itself, as far as the code generators tell orders apart: an
   acquire load is a sequentially consistent one to them */
enum class MemoryOrder : uint8_t { SequentiallyConsistent, Release, Relaxed };

/* width bits from bit shift of the bytes at an address */
struct BitSpan {
    uint32_t shift = 0;
    uint32_t width = 0;
    bool is_signed = false;
};

struct Place {
    Value address;
    Scalar scalar = Scalar::I64;
    uint32_t align = 1;
    bool is_volatile = false;
    /* a bit-field: width bits from bit shift of the bytes at address,
       which are unit bytes (at most 8); width 0: none; unit 0: those bytes
       that the bits are in, at any address (more than 64 bits:
       WideValues::load_bit_field) */
    uint8_t shift = 0, unit = 0;
    uint16_t width = 0;
    AliasTag tag = AliasTag::Anything;
    MemoryOrder order =
        MemoryOrder::SequentiallyConsistent; /* atomic_load, atomic_store */
};

struct Label {
    uint32_t id = 0;
    /* a branch's operand (the label's block once finish maps it) */
    operator vir::BlockId() const
    {
        return {id};
    }
};

/* one arm of a switch: the selector values lo..hi (inclusive, unsigned at
   the selector's width) go to target */
struct SwitchArm {
    uint64_t lo = 0, hi = 0;
    Label target;
};

/* [ext:gnu_labels_as_values] the code generator's reference to label number `label` of C's front end */
constexpr uint32_t label_reference(uint32_t label)
{
    return 2U << 28 | label;
}

/* a function of C's whose variables take more bytes than this is not inlined: each caller would carry that storage for
   its whole frame (V8's BuildAdaptor: a 128 KiB buffer).  clang inlines one when its cost allows; gcc bounds the
   frame's growth (large-stack-frame) */
inline constexpr uint64_t inline_frame_max = 16384;

/* [ext:gnu_labels_as_values] the labels of a built function whose address
   is taken: the code generator's reference to each, in the order of the
   computed gotos' targets; dispatches: the function has a goto * */
struct NamedBlocks {
    common::Owned<common::vector<uint32_t>> references;
    bool dispatches = false;
    /* no_stack_protector */
    bool unprotected = false;
    /* no call of it is inlined: what the front end knows, and its VIR does not say */
    bool stays = false;
    /* -g: what the debug records need of the body, in order: a block entered
       (DebugEnter), left (DebugLeave), a variable declared (DebugLocal: its
       symbol), a statement at a location (DebugPosition), each as
       kind << 28 | payload */
    common::Owned<common::vector<uint32_t>> debug_events;
};
namespace debug_event
{
inline constexpr uint32_t Enter = 1, Leave = 2, Local = 3, Position = 4;
} // namespace debug_event

/* a scalar of an aggregate, at its offset: what the calling conventions
   classify ([abi:calls]'s C rules; a front end flattens its classes, bases
   and arrays into these) */
struct Field {
    uint64_t offset = 0;
    Scalar scalar = Scalar::I64;
    /* a whole vector of this many bytes (8 or 16), else 0 */
    uint8_t vector = 0;
    /* a _Float16 or __bf16: two bytes of the floating-point class (U16) */
    bool half = false;
    /* an x87 long double (SysV's classes X87 and X87UP) */
    bool x87 = false;
    /* of SysV's MEMORY class, and so the whole aggregate: a vector of
       several __int128 */
    bool memory = false;
    /* the first of an __int128's two words */
    bool wide_integer = false;
    /* an array of no elements: nothing, but what has it is none of AAPCS64's
       homogeneous aggregates */
    bool no_elements = false;
};

/* how the target passes an aggregate (SPEC-vir.md 9.1's group) */
struct Passing {
    enum class Kind : uint8_t {
        Registers, /* pieces in registers, each 8 bytes or one float */
        Memory,    /* an argument by value in memory: the bytes' address */
        Result,    /* a result in memory the caller provides (sret) */
    };
    Kind kind = Kind::Memory;
    uint8_t pieces = 0;
    /* each piece's class (vir::VirClassInt, F32, F64) and offset */
    std::array<uint8_t, 4> classes = {};
    std::array<uint8_t, 4> offsets = {};
    uint64_t size = 0;
    uint32_t align = 1;
    /* a result on the x87 stack (SPEC-vir.md 7.6.3) */
    bool x87 = false;
    /* one v128 of WebAssembly's simd128 (vir::GROUP_SIMD) */
    bool simd = false;
    /* a vector or predicate of Arm's SVE, in memory to VIR
       (vir::GROUP_SCALABLE) */
    bool scalable = false;
    /* on the stack it takes its size rounded up to this many bytes: whole
       words, or 1 for what Apple's arm64 packs, a _Float16 and AAPCS64's
       homogeneous aggregates, and 4 for its vectors of at most 4 bytes */
    uint8_t stack_unit = 8;
    /* AAPCS64's result of two or four integers of this many bytes each, in
       all at most 4, widened to fill the 8 of its one piece; else 0 */
    uint8_t widened_lane = 0;
    /* a vector of bool whose lanes travel apart from each other: how many,
       else 0; each in bit_bytes bytes of the one piece, or, where those are
       0, in a general register of its own: a result's pieces, and as many
       arguments of 4 bytes */
    uint8_t bits = 0;
    uint8_t bit_bytes = 0;
    /* Windows x64's vector wider than the registers: each piece is the address of so many bytes of a copy, and an
       argument; else 0 */
    uint8_t part_bytes = 0;

    static constexpr uint32_t pieces_max = 128;
    uint8_t piece_class(uint32_t i) const
    {
        return classes[std::min<uint32_t>(i, 3)];
    }
    /* each piece is an argument */
    bool is_arguments() const
    {
        return kind == Kind::Registers && ((bits && !bit_bytes) || part_bytes);
    }
};

/* [ext:gnu_asm_statements] the register a clobber or a register variable
   names, into integer or vector (neither: "memory", "cc" and the like);
   false: one the function cannot give up, or unknown */
bool asm_clobber(vir::Target target, const char *name, uint32_t &integer,
                 uint32_t &vector);
/* the descriptor bits (builder.cppm's VIR_ASM_STAND_IN) of an operand bound to
   general register reg when the allocator may not hold reg, 0 when it may */
uint32_t asm_stand_in_bits(vir::Target target, uint32_t reg);
/* ... of one bound to vector register reg */
uint32_t asm_vector_stand_in_bits(vir::Target target, uint32_t reg);
/* the number of the vector register a register variable's name has, none if
   it names no such register */
std::optional<uint32_t> asm_vector_register(vir::Target target,
                                            const char *name);
/* ... and of the general register, which the function can give up */
std::optional<uint32_t> asm_general_register(vir::Target target,
                                             const char *name);
/* [impl.clang] whether a letter of constraint takes an inline asm's integer
   constant value, of a type of bits bits (_Bool: 1), as an immediate; printed:
   what its text has, the bits sign-extended (an unsigned type's too), or for
   arm64's I, K, L, M and N zero-extended (a signed type's too) */
bool asm_immediate(vir::Target target, const char *constraint, int64_t value,
                   uint64_t bits, int64_t &printed);
/* [impl.clang] the descriptor bits of an immediate operand of scalar s whose value is no constant yet: whether it
   is one, and fits the constraint, is asked when its code is made, as LLVM asks (-O1 and up: it may be inlined) */
uint32_t asm_open_bits(Scalar s);
/* ... and the scalar of that size whose value, extended to an i64, its text has */
Scalar asm_open_scalar(vir::Target target, const char *constraint, Scalar s);
/* the width of a constant of scalar s for asm_immediate */
uint64_t asm_constant_bits(Scalar s);

/* how large an object passed is.  natural_align: the alignment its members
   ask for, without the one the class's own declaration does, which AAPCS64
   places an argument by (B.6: the "natural alignment" of a composite type) */
struct Extent {
    uint64_t size = 0;
    uint32_t align = 1;
    uint32_t natural_align = 1;
};

/* a scalar VIR has no scalar of, held as an object */
enum class Extended : uint8_t {
    Int128,
    /* a _BitInt of 65 to 128 bits */
    BitInt128,
    X87,
    X87Complex,
    Binary128,
    /* _Float16 and __bf16 */
    Half,
};

/* a vector and what its lanes are */
struct VectorShape {
    enum class Lane : uint8_t {
        Integer,
        Int128,
        Double,
        /* a narrower floating-point type */
        Floating,
        /* one bit each: a vector of bool */
        Bit,
    };
    uint64_t size = 0;
    uint32_t align = 1;
    uint32_t lanes = 1;
    Lane lane = Lane::Integer;
};

/* how a function's arguments and result travel, by the target's rules alone
   (what the language says, such as a class passed by address because its
   copy constructor is not trivial, is the front end's): AAPCS64 (Linux and
   Apple), the SysV x86-64 psABI and, where microsoft, Windows x64's
   convention, whose code generator is x86-64 Linux's.  Each answers false
   for what its rules do not cover yet (passing-rules.cpp) */
struct PassingRules {
    vir::Target target = vir::Target::X8664linux;
    bool microsoft = false;
    /* the widest vector register the function uses */
    uint32_t vector_bytes = 16;
    /* a binary128 long double's alignment (Emscripten: 8) */
    uint32_t binary128_align = 16;
    /* WebAssembly's simd128: a vector is passed as a v128 */
    bool wasm_simd = false;

    /* in memory whatever its bytes are */
    static Passing in_memory(const Extent &of, bool result);
    /* SysV 3.2.3: an argument through the ellipsis that would travel in a
       register of over 16 bytes is in memory */
    static Passing unnamed(const Passing &named);
    /* arm64 Windows: an argument of a variadic function, named or not, is
       in general registers whatever its members, or by the address of a copy
       when over 16 bytes */
    Passing variadic(const Passing &named) const;
    Passing extended(Extended kind, bool result) const;
    bool vector(const VectorShape &of, bool result, Passing &out) const;
    bool bits(const VectorShape &of, bool result, Passing &out) const;
    /* an aggregate its size alone decides, so that a front end need not
       list a large one's fields; false: aggregate() decides */
    bool aggregate_by_size(const Extent &of, bool result, Passing &out) const;
    /* ... made of fields, which it sorts by offset (a union's overlap, a
       bit-field is one U8 per byte it occupies, a packed class's may be
       unaligned) */
    bool aggregate(Field *fields, uint32_t count, const Extent &of, bool result,
                   Passing &out) const;
    /* [impl.clang] an _Atomic vector */
    bool atomic_vector(const VectorShape &of, bool result, Passing &out) const;
    /* [impl.clang] an _Atomic class */
    bool atomic_aggregate(const Extent &of, bool result, Passing &out) const;
};

/* the bytes of a pointer in memory (a Scalar::Ptr's value has eight) */
uint32_t pointer_bytes(vir::Target target);

/* an object's pieces, of which most have at most four */
using Pieces = std::array<Value, Passing::pieces_max>;

/* a signature (SPEC-vir.md 9) under construction: scalars in registers and
   aggregates as PassingRules says */
class Signature
{
  public:
    /* the result: none, one scalar, or an aggregate */
    void result(Scalar s);
    void result(const Passing &p);
    /* unnamed: an argument passed through a variadic signature's ... */
    void parameter(Scalar s, bool unnamed = false);
    void parameter(const Passing &p, bool unnamed = false);
    void variadic()
    {
        is_variadic = true;
    }
    /* x86-64, the Microsoft convention (Windows) */
    void microsoft()
    {
        is_microsoft = !is_system_v;
    }
    /* System V's, in a program for Windows x64 too */
    void system_v()
    {
        is_system_v = true;
    }
    bool is_of_microsoft() const
    {
        return is_microsoft;
    }
    /* clang's preserve_none (x86-64 and arm64) */
    void preserve_none()
    {
        preserves_none = true;
    }
    /* the words of section 9's layout, a pointer of `pointer_bytes` */
    const uint32_t *words(uint32_t *count, uint32_t pointer_bytes = 8);

  private:
    static void group(common::Owned<common::vector<uint32_t>> &out, Scalar s,
                      uint32_t flags);
    static void group(common::Owned<common::vector<uint32_t>> &out,
                      const Passing &p, bool result, uint32_t flags = 0);
    common::Owned<common::vector<uint32_t>> argument_words, built;
    /* the parameters that are pointers, by number */
    common::Owned<common::vector<uint32_t>> pointers;
    std::array<uint32_t, 2> result_words = {};
    uint32_t groups = 0;
    bool has_result = false, is_variadic = false, is_microsoft = false,
         is_system_v = false, preserves_none = false, result_is_pointer = false;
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

/* the run-time helpers (compiler-rt's and libgcc's names) of the types VIR
   has no operations on (SPEC-vir.md 7.6, and __int128) */
enum class Runtime : uint8_t {
    Udivti3,
    Divti3,
    Umodti3,
    Modti3,
    Floattisf,
    Floattidf,
    Floatuntisf,
    Floatuntidf,
    Fixsfti,
    Fixdfti,
    Fixunssfti,
    Fixunsdfti,
    Addtf3,
    Subtf3,
    Multf3,
    Divtf3,
    Eqtf2,
    Netf2,
    Lttf2,
    Letf2,
    Gttf2,
    Getf2,
    Extenddftf2,
    Extendsftf2,
    Trunctfdf2,
    Trunctfsf2,
    Floatsitf,
    Floatditf,
    Floatunsitf,
    Floatunditf,
    Floattitf,
    Floatuntitf,
    Fixtfsi,
    Fixtfdi,
    Fixunstfsi,
    Fixunstfdi,
    Fixtfti,
    Fixunstfti,
    Extendxftf2,
    Trunctfxf2,
    Truncsfbf2,
    Truncdfbf2,
    Truncxfbf2,
    Trunctfbf2,
    Extendhfsf2,
    Truncsfhf2,
    Truncdfhf2,
    Truncxfhf2,
    Trunctfhf2,
    Floattixf,
    Floatuntixf,
    Fixxfti,
    Fixunsxfti,
    /* [ext:gnu_complex] Annex G's product and quotient */
    Mulsc3,
    Muldc3,
    Divsc3,
    Divdc3,
    Mulxc3, /* x87's long double */
    Divxc3,
    Multc3, /* binary128 */
    Divtc3,
    /* [ext:gnu_library_builtins] libatomic's, of an object of any size */
    AtomicLoad,
    AtomicStore,
    AtomicExchange,
    AtomicCompareExchange,
    /* ... of 16 bytes, an __int128 */
    AtomicLoad16,
    AtomicStore16,
    AtomicExchange16,
    AtomicCompareExchange16,
    AtomicFetchAdd16,
    AtomicFetchSub16,
    AtomicFetchAnd16,
    AtomicFetchOr16,
    AtomicFetchXor16,
    AtomicFetchNand16,
    /* libgcc's __clear_cache */
    ClearCache,
};
/* h as the reference of a symaddr, which the back end resolves */
uint32_t runtime_reference(Runtime h);
/* MinGW's __main, which main calls first: the constructors */
uint32_t mingw_main_reference();
/* the name of the function such a reference is to; null: it is another kind */
const char *runtime_name(uint32_t reference);

/* an i64 operand and how its bits are read */
struct Signed {
    Value value;
    bool is_signed = false;
};

/* the types' symbols of the exceptions a landing pad's filter lets pass
   (SPEC-vir.md 8.8): one of another type gives a negative selector */
struct ExceptionFilter {
    const uint32_t *types;
    uint32_t count;
};

/* a product that a sum may be fused with: its fmul, and VirInsnFlagNegp
   where the value is that negated */
struct Product {
    uint32_t insn = 0; /* 0: none */
    uint32_t flags = 0;
};
/* the product that value v of f is, but of constants: that is folded, and
   rounded on its own */
Product product_of(const vir::Function &f, uint32_t v);
/* left + right or, subtracts, left - right, one of which is the product, in
   one operation that rounds once; a negated operand is a flag */
vir::Insn fused_sum(const vir::Function &f, bool subtracts, Product product,
                    bool product_is_left, uint32_t left, uint32_t right);

/* the most bytes that stack_allocate makes a slot of */
inline constexpr int64_t STATIC_ALLOCATION_MAX = 1 << 20;

class FunctionBuilder
{
  public:
    /* f is the function VIR's thread context builds into (vir::function_begin);
       symbol is the reference the back end resolves (reference_make).
       wraps: signed arithmetic wraps round (-fwrapv), whatever binary() is told;
       signals: compare() of floating-point numbers raises "invalid" for any
       NaN, but for == and != (the program reads the exceptions raised) */
    FunctionBuilder(vir::Function *f, vir::Target target, uint32_t symbol,
                    Signature &signature, bool windows = false,
                    bool wraps = false, bool signals = false);
    uint32_t pointer_size() const
    {
        return pointer_bytes(f->target);
    }
    FunctionBuilder(const FunctionBuilder &) = delete;
    FunctionBuilder &operator=(const FunctionBuilder &) = delete;

    /* the incoming piece of parameter group g, of a scalar s; every
       parameter is read before any other instruction (SPEC-vir.md 9.3) */
    Value parameter(uint32_t g, Scalar s);
    /* the parameter is a reference: not null, and to an object of this alignment */
    void parameter_is_reference(Value parameter, uint32_t alignment);
    /* it points to this many bytes that can be read, wherever the function is */
    void parameter_is_readable(Value parameter, uint64_t bytes);
    /* a scalar from its signature piece (an integer in a whole register):
       a parameter's or a call result's */
    Value from_piece(Value v, Scalar s);
    /* the signature piece of a scalar s: an integer extended to 64 bits as
       its type says (clang's signext and zeroext), others as they are;
       return_value and call take pieces, never narrower integers */
    Value to_piece(Value v, Scalar s);

    /* a frame object: its address */
    /* the source location of the instructions appended from now on */
    void location(uint32_t at);
    /* -g: the source variable `symbol` is the memory of slot (a slot()
       value) from here on (symbol 0: no -g); keep: it stays memory;
       indirect: the slot holds the variable's address (-O0 only) */
    void describe(Value slot, uint32_t symbol, bool keep,
                  bool indirect = false);
    /* ... it is `value`, from here on */
    void describe_value(Value value, uint32_t symbol);
    /* the variable has no value from here on */
    void describe_end(uint32_t symbol);
    /* hint: a proposed frame offset; slots whose [hint, hint + size) overlap
       may share bytes, so the caller guarantees they never live at once
       (SPEC-vir.md 6.8) */
    Value slot(uint64_t size, uint32_t align, int64_t hint = INT64_MIN,
               uint32_t flags = 0);
    /* a coroutine's body (coroutine-frame.cpp), whose one parameter is its
       frame: finish() moves the slots, and the values used after a
       suspension, there, behind the first `header` bytes; its size is
       frame_size() then.  A slot made while `on_stack` is set stays out of
       it: not used after a suspension */
    void frame_in(uint64_t header)
    {
        frame_header = header;
    }
    uint64_t frame_size() const
    {
        return frame_bytes;
    }
    bool on_stack = false;
    Value integer(vir::Type t, int64_t value);
    Value floating(vir::Type t, double value);
    Value symbol_address(uint32_t symbol);
    /* an offset goes into the address of a symbol that needs no load: where no pass does it (x86-64 without
       optimization), and where each address is made where it is used (WebAssembly, arm64 Windows) */
    void offsets_into_symbols(cc::Unit *of)
    {
        symbols = of;
        is_direct = &FunctionBuilder::asm_address_is_direct;
    }
    /* bytes (an i64) taken from the stack, 16-byte aligned; given back by a
       stack_restore to a stack_save from before, or at the return
       (SPEC-vir.md alloca) */
    Value stack_allocate(Value bytes);
    /* the next address aligned so, pointer or above */
    Value align_up(Value pointer, uint32_t align);
    Value stack_save();
    /* __builtin_setjmp and __builtin_longjmp of a five-word buffer: the
       first returns twice, the second ends the block */
    Value set_jump(Value buffer);
    void long_jump(Value buffer);
    void stack_restore(Value saved);
    /* SPEC-vir.md 8.6: the asm statement the back end knows as statement,
       words its descriptor list (the output count, the input count, the
       register outputs' descriptors, each input's descriptor and value, the
       integer and float clobbers); t: void, the one register output's type,
       or multi, whose results asm_result takes right after */
    Value inline_assembly(uint32_t statement, const uint32_t *words,
                          uint32_t count, vir::Type t);
    Value asm_result(Value statement, vir::Type t, uint32_t k);
    /* x86-64: an asm statement's memory operand at `address` takes no
       register (`names_r12`: the statement names that register) */
    bool asm_address_is_direct(cc::Unit *c, Value address,
                               bool names_r12) const;
    /* `address` is a symbol's, which no table has to be read for */
    bool asm_address_is_symbol(cc::Unit *c, Value address) const;
    /* a slot asks for more alignment than the stack has: its frame needs a
       register for the slots' base */
    bool realigns_frame() const;
    /* an x86 builtin's stencil asm (codegen::X86StencilCode's code and
       constants), the block of its result and operands at block */
    void stencil(uint32_t code, Value block, uint32_t constants);
    /* WebAssembly's ref.test of the function at pointer, against the one that the front end's type is a pointer to */
    Value function_test(Value pointer, uint32_t type);
    /* ... of asm goto (8.6), which ends the block: targets[0] the
       fallthrough, then a label per label of the template, each reached from
       here alone (place_alone) */
    void inline_assembly_goto(uint32_t statement, const uint32_t *words,
                              uint32_t count, const Label *targets,
                              uint32_t target_count);
    /* the address of this thread's object of thread-local symbol, by TLS
       model 0 local-exec, 1 initial-exec or 2 general dynamic */
    Value thread_address(uint32_t symbol, int model);

    Value load(const Place &p);
    /* a 16-byte vector of type t (SPEC-vir.md 7.5) at an address aligned
       to at least 8 */
    Value load_vector(Value address, vir::Type t, uint32_t align);
    void store_vector(Value address, Value v, uint32_t align);
    /* x86's operator code (vir::Op::X86) of vectors or of a vector and
       another, giving type t */
    Value x86(vir::Type t, Value a, Value b, uint32_t code);
    /* ... WebAssembly's (vir::Op::Wasm, arch/wasm/vector-operators.h), y x
       again for an instruction of one operand */
    Value wasm(vir::Type t, Value x, Value y, uint32_t code);
    /* ... arm64's (vir::Op::Neon): its word without registers; y x again, and
       vir::NeonUnary in the word, for one that reads one register */
    Value neon(vir::Type t, Value x, Value y, uint32_t word);
    /* the lanes of x and y, of their type, all ones where x c y, else zero */
    Value compare_lanes(Compare c, Value x, Value y, bool is_signed);
    /* ... row `row` of wasm::effect_operators, on as many of the operands as
       it has (vir::Op::Wasmeffect) */
    Value wasm_effect(vir::Type t, Value x, Value y, Value z, uint32_t row);
    /* the two vectors' bytes, choices[k] in byte k (vir::Op::Vshuffle) */
    Value shuffle_bytes(vir::Type t, Value x, Value y,
                        const std::array<uint8_t, 16> &choices);
    /* the two 64-bit words of an __int128 */
    struct Words {
        Value low, high;
    };
    /* x shifted by count, an i32 of 0 to 127, without branches */
    Words shift_words(bool left, bool is_signed, Words x, Value count);
    /* ... of three operands (vir::Op::X86Dot), flag naming which */
    Value x86_dot(vir::Type t, uint32_t flag, Value a, Value b, Value c);
    /* a lane loaded from base plus each lane of indices (vir::Op::X86Gather); with a mask, the
       lanes it leaves out are source's */
    Value x86_gather(vir::Type t, uint32_t flags, Value indices, Value base,
                     Value source = {}, Value mask = {});
    /* AVX-512's load (else others) and store of the lanes that mask names; flags: X86MaskLoad's */
    Value x86_mask_load(uint32_t flags, Value address, Value others,
                        Value mask);
    void x86_mask_store(uint32_t flags, Value address, Value v, Value mask);
    /* v is a constant of the function (an address of a slot or symbol, a
       number): a landing pad may read it where it stands */
    bool is_constant(Value v) const;
    /* an integer constant's bits, sign-extended to 64 */
    /* v << by; no_signed_wrap: no bit that differs from the sign is lost */
    Value shift_left(Value v, uint32_t by, bool no_signed_wrap);
    bool constant_bits(Value v, uint64_t &bits) const;
    /* per bit: mask ? a : b, on 16-byte vectors of type t */
    Value bit_select(vir::Type t, Value mask, Value x, Value y);
    /* a 16-byte vector of zeros with the i32 v in lane 0 */
    Value low_lane(Value v);
    /* a 16-byte vector with the i64 v in both lanes */
    Value splat(Value v);
    /* a vector of type t (4 lanes of 32 bits or 2 of 64) with v in every
       lane, and one with v in lane `lane` of vector `vec` */
    Value splat_lanes(vir::Type t, Value v);
    Value insert_lane(vir::Type t, Value vec, Value v, uint32_t lane);
    /* a constant vector of 16 bytes or more, by its words of 32 bits, the low one first (x86-64, WebAssembly) */
    Value vector_constant(vir::Type t, const uint32_t *words);
    /* lane `lane` of vec, a t */
    Value extract_lane(vir::Type t, Value vec, uint32_t lane);
    bool targets_x86_64() const
    {
        return x86_64;
    }
    void store(const Place &p, Value v);
    /* at most 64 bits as an integer of 64, and its low ones stored: in the
       bytes that hold them, which may be nine at any address, and no others */
    Value load_bits(Value at, BitSpan bits, bool is_volatile);
    void store_bits(Value at, BitSpan bits, Value value, bool is_volatile);
    /* size bytes (a constant) from src to dst: the same or disjoint; a volatile copy is never dropped */
    void copy(Value dst, uint32_t dst_align, Value src, uint32_t src_align,
              uint64_t size, bool is_volatile = false);
    /* the size bytes at object, just made, written once more, by volatile stores: a volatile
       object's initialization, which nothing drops */
    void write_volatile(Value object, uint32_t align, uint64_t size);
    /* size bytes at dst set to byte */
    void fill(Value dst, uint32_t align, uint8_t byte, uint64_t size);

    /* integer and float arithmetic of a and b, of the same type; signedness
       picks division, remainder and right shift, no_signed_wrap flags signed
       integer arithmetic (C++'s undefined overflow) */
    Value binary(Binary op, Value a, Value b, bool is_signed,
                 bool no_signed_wrap);
    /* a over b, signed, of which it is a multiple: the bytes between two pointers and an
       element's */
    Value exact_quotient(Value a, Value b);
    Value negate(Value a);
    /* the square root of a float (f32 or f64) */
    Value square_root(Value a);
    /* a * b + c with one rounding */
    Value fused_multiply_add(Value a, Value b, Value c);
    /* left + right or left - right, fused with an operand that is a product:
       the left one first; none where neither is */
    std::optional<Value> fused_with_product(bool subtracts, Value left,
                                            bool left_may, Value right,
                                            bool right_may);
    /* the address bytes (an i64) past p, and the same for a constant */
    Value offset(Value p, Value bytes);
    Value offset(Value p, int64_t bytes);
    /* p as a constant when it is a symbol's address and a known offset, else p */
    Value constant_address(Value p) const;
    /* a - b in bytes, an i64 */
    Value difference(Value a, Value b);
    /* an i32 0 or 1 */
    Value compare(Compare c, Value a, Value b, bool is_signed);
    /* ... of floating-point numbers, as isless and its like: a quiet NaN
       raises nothing, also where compare()'s do */
    Value compare_quiet(Compare c, Value a, Value b);
    /* ... whether they have no order (one is a NaN), or are not equal and have one: fcmp's codes */
    enum class Order : uint8_t { Unordered = 6, LessOrGreater = 7 };
    Value compare_order(Order order, Value a, Value b);
    /* an i32 1 where condition, which is read nowhere else, is 0 */
    Value opposite(Value condition);
    /* what was made since position() said `from`, whose values nothing reads, goes, if all it does is compute
       and read memory */
    uint32_t position() const;
    void forget(uint32_t from);
    /* yes where condition, an i32, is not 0 */
    Value select(Value condition, Value yes, Value no);
    /* the value of a as type to (from's signedness extends) */
    Value convert(Value a, Scalar from, Scalar to);

    /* control: a label placed falls through from the open block */
    Label label();
    void place(Label l);
    /* ... whose block no label placed next shares: it has one predecessor */
    void place_alone(Label l);
    void branch(Label to);
    /* the jump back to the head of a loop that may be taken to end (C11 6.8.5p6,
       [intro.progress]/1): one that does nothing goes */
    void branch_back(Label to);
    /* `expected`: which way the source says it goes, if it does ({}, not
       std::nullopt: cl then fails in every file that imports this) */
    void branch_if(Value condition, Label if_true, Label if_false,
                   std::optional<bool> expected = {});
    /* ... to if_false first: what a test for leaving is, when if_true is placed next (an integer comparison just
       made is turned round) */
    void branch_unless(Value condition, Label zero, Label not_zero,
                       std::optional<bool> expected = {});
    /* a branch to one of the two that settle(), before finish, says: what only
       the other leads to goes */
    uint32_t branch_later(Label if_true, Label if_false);
    void settle(uint32_t branch, bool holds);
    /* the block that is open, from 1; and which lead to which, once all labels
       are placed */
    uint32_t open_number() const
    {
        return f->block_count;
    }
    struct Edge {
        uint32_t from = 0, to = 0;
    };
    void edges(common::vector<Edge> &out);
    /* a VIR switch on selector (an i32 or i64) by the arms, which are
       sorted and disjoint (SPEC-vir.md 6); the lowering picks a jump
       table, a bit set or a search */
    void switch_on(Value selector, Label fallback, const SwitchArm *arms,
                   uint32_t count);
    /* the address of the label placed at l is reference (a
       symbol_address); a goto * to such an address */
    void named_label(Label l, uint32_t reference);
    void indirect_branch(Value address);
    /* after finish */
    void take_named_blocks(NamedBlocks &out);
    /* -finstrument-functions: calls enter(self, call site) here, and exit
       before each return from now on */
    void instrument(uint32_t enter, uint32_t exit, uint32_t self);
    /* v is the result's piece (to_piece) */
    void return_value(Value v);
    /* v, a scalar of type s: the caller reads no more of a narrow one than it has */
    void return_scalar(Value v, Scalar s);
    void return_void();
    /* control does not reach here (undefined behaviour, a noreturn call) */
    void trap();
    /* the program does not come here */
    void unreachable();
    /* __builtin_debugtrap: a breakpoint execution may resume from */
    void debugtrap(uint32_t immediate);
    /* x86-64: the line at address is wanted in the cache, `locality` 0 to 3 (the nearest); is_write: to be written
       (PRFCHW) */
    void prefetch(Value address, uint32_t locality, bool is_write);
    /* an arm64 hint or barrier instruction, as its 32-bit word */
    void hint(uint32_t word);
    /* arm64's floating-point control register (FPCR), an i64 */
    Value fp_control();
    /* FLT_ROUNDS by it, an i32: (FPCR + (1 << 22)) >> 22 & 3, as clang */
    Value rounding_mode();
    /* a CRC32C updated with the low 1 << width_log2 bytes of data (x86's
       crc32 instruction, arm64's crc32c), as a 64-bit value */
    Value crc32c(Value seed, Value data, uint32_t width_log2);
    /* whether code emitted now is unreachable (the block has ended) */
    bool is_terminated() const
    {
        return terminated;
    }

    /* a call of callee (a symbol_address, or a function pointer) with
       signature, arguments as pieces (to_piece); the result scalar's value */
    Value call(Value callee, Signature &signature, const Value *arguments,
               uint32_t count, Scalar result, bool has_result);
    /* the same without arguments */
    Value call(Value callee, Signature &signature, Scalar result,
               bool has_result)
    {
        return call(callee, signature, nullptr, 0, result, has_result);
    }
    /* the same with the values of every group's pieces (an sret pointer
       first, SPEC-vir.md 9.2): the result's pieces in results */
    void call(Value callee, Signature &signature, const Value *arguments,
              uint32_t count, const Passing *result, Value *results);

    /* the next call is a `call musttail` (SPEC-vir.md): the frame's end and
       a jump to the callee */
    void musttail_next()
    {
        musttail = true;
    }
    /* the next call is a new-expression's allocation, never null, or a delete-expression's
       deallocation (VirInsnFlagCallAllocation) */
    void allocation_next()
    {
        allocation = true;
    }

    /* exceptions (SPEC-vir.md 8.8): the personality routine; while an unwind
       label is set every call is an invoke that unwinds to it */
    void personality(uint32_t symbol);
    void unwind_to(Label pad)
    {
        unwind = pad;
    }
    /* places pad, a landing pad that cleans up or catches everything: the
       exception's address */
    Value landing_pad(Label pad, bool catch_all);
    /* ... or one with a clause per caught type's symbol (0: catch (...)),
       and the selector, which selects() compares */
    Value landing_pad(Label pad, const uint32_t *types, uint32_t count,
                      bool cleanup, Value &selector,
                      std::optional<ExceptionFilter> filter = {});
    Value selects(Value selector, uint32_t type);
    void resume(Value exception);
    /* the same with the pad's selector: a function that may be copied to an invoke */
    void resume(Value exception, Value selector);
    /* returns; the next call of the function goes on at l (SPEC-vir.md 8.9) */
    void suspend(Label l);
    /* what is at address, if that is a slot, is not needed any more */
    void end_slot(Value address);

    /* a function with ... (VF_VARIADIC), and the va_list at list initialized
       (SPEC-vir.md 7, va_start) */
    void variadic();
    void start_list(Value list);
    /* the address of the next argument of the va_list at list, passed as p,
       which the list moves past: va_arg as clang expands it, for AAPCS64's
       va_list (not Apple's) and SysV x86-64's __va_list_tag (3.5.7); none
       on another target.  microsoft_list: Windows x64's, in a System V
       function too */
    Value next_argument(Value list, const Passing &p,
                        bool microsoft_list = false);

    /* __builtin_constant_p of a number: 1 where a is a constant once this is
       inlined and simplified, else 0 */
    Value is_known(Value a);
    /* __builtin_object_size: the bytes from address to the end of its object
       where that is known then; else -1, or 0 where the least is asked for */
    Value object_size(Value address, bool least);
    /* clz, ctz, popcnt or bswap of an i32 or i64, of its type */
    Value bits(vir::Op op, Value a, uint16_t flags = 0);
    /* x o y in infinite precision, `stored` its low bits; whether `to`
       does not hold it */
    Value mixed_overflow(Binary o, Signed x, Signed y, Scalar to,
                         Value &stored);
    /* the floating value without its sign */
    Value absolute(Value a);
    /* sequentially consistent atomics on a place of 4 or 8 bytes (aload,
       astore, axchg, axadd: the old value) and the full barrier */
    Value atomic_load(const Place &p);
    void atomic_store(const Place &p, Value v);
    Value atomic_exchange(const Place &p, Value v);
    Value atomic_add(const Place &p, Value v);
    /* desired stored if the place holds expected (acas); the old value */
    Value atomic_compare_exchange(const Place &p, Value expected,
                                  Value desired);
    /* the high 64 bits of the 128-bit product of two i64 */
    Value multiply_high(Value a, Value b, bool is_signed);
    /* the same bits as type to (i32 with f32, i64 with f64) */
    Value bitcast(Value a, vir::Type to);
    void fence();
    /* an instruction of no operands that reads and writes all exposed memory; Compiler: none */
    void barrier(vir::BarrierKind kind);
    /* __builtin_frame_address, __builtin_return_address */
    Value frame_address(uint32_t level);
    /* the frame Windows' _setjmp is told (virbuild_jump_frame()) */
    Value jump_frame();
    Value return_address(uint32_t level);
    /* an x87 instruction on the 16-byte objects at a (SPEC-vir.md 7.6.3):
       its result of type t, or none */
    Value x87(vir::Type t, Value a, Value b, uint32_t code);
    /* arm64: a half (an i32's low 16 bits) as an f32 or f64, and back */
    Value half_extend(Value a, vir::Type to);
    Value half_round(Value a);

    /* aggregates: piece p of parameter group g; the sret pointer
       (SPEC-vir.md 9.3) */
    Value parameter_piece(uint32_t g, uint32_t p, uint8_t piece_class);
    /* the pieces of the parameter that is p, from group g of the signature;
       the group after it */
    uint32_t parameter_pieces(uint32_t g, const Passing &p, Value *pieces);
    Value result_pointer();
    /* an aggregate's pieces read from the object at address (of alignment
       align), and stored to it */
    void load_pieces(const Passing &p, Value address, uint32_t align,
                     Value *pieces);
    void store_pieces(const Passing &p, Value address, uint32_t align,
                      const Value *pieces);
    void load_bits(const Passing &p, Value address, Value *pieces);
    void store_bits(const Passing &p, Value address, const Value *pieces);
    void copy_widened(const Passing &p, Value to, Value from, uint32_t align,
                      bool widens);
    /* a return of an aggregate's pieces; of an sret result (nothing) */
    void return_pieces(const Passing &p, const Value *pieces);

    /* to be optimized, before finish(): the returns of a value are jumps to one that all share, where the passes see
       the ways join; early-returns makes them returns again */
    void join_returns();
    /* the labels to blocks, then VIR's canonical form; false: a limit of VIR
       (SPEC-vir.md 18) or a label branched to but never placed */
    bool finish();
    /* finished: the blocks seldom reached are marked, for the inliner */
    void mark_cold_blocks();

  private:
    Value divide_by_power_of_two(vir::Op o, Value a, Value b);
    void open_block();
    /* vir::emit and vir::emit_of into the open block; after a return or a
       jump, a block of its own nothing reaches, which canon removes */
    template <vir::Op O, typename... A> Value emit(const A &...operands)
    {
        if (terminated)
            open_block();
        return vir::emit<O>(f, operands...);
    }
    template <vir::Op... Os, typename... A>
    Value emit_of(vir::Op op, const A &...operands)
    {
        if (terminated)
            open_block();
        return vir::emit_of<Os...>(f, op, operands...);
    }
    /* the value of an operation on integer constants; of x and a constant that changes nothing, x */
    std::optional<Value> folded(const vir::Insn &operation);
    /* an integer's register type changed, or its low bytes extended: Trunc or Ext */
    Value resized(vir::Op op, vir::Type t, uint32_t flags, Value v);
    /* a was compared last, and nothing was made behind it */
    bool is_last_comparison(Value a) const;
    void terminate(Value branch);
    /* the branches' labels to their blocks; false: one never placed */
    bool labels_resolve();
    uint16_t memory_flags(const Place &p) const;
    Place unit_piece(const Place &p, uint32_t done);
    Value next_argument_darwin(Value list, const Passing &p);
    Value next_argument_wasm(Value list, const Passing &p);
    Value next_argument_a64(Value list, const Passing &p);
    Value next_argument_x64(Value list, const Passing &p);
    /* a va_list's field of 4 or 8 bytes */
    Place list_field(Value list, int64_t at, Scalar s);
    /* the call or, with an unwind label, invoke of a signature and values;
       leaves the block the result is defined in open */
    Value call_instruction(vir::Type t, Value callee, Signature &signature,
                           const Value *arguments, uint32_t count);

    vir::Function *f;
    common::Owned<common::vector<uint32_t>>
        label_blocks; /* label id - 1 -> block + 1 (0: unplaced) */
    uint32_t unshared_block =
        0; /* block_count while that block takes no other label */
    common::Owned<common::vector<uint32_t>>
        terminators; /* branch instructions to remap */
    common::Owned<common::vector<uint32_t>>
        argument_words; /* scratch for call and br extras */
    Label unwind;
    NamedBlocks named;
    uint64_t frame_header = 0, frame_bytes = 0;
    common::Owned<common::vector<uint32_t>> stack_slots;
    common::Owned<common::vector<uint32_t>>
        named_labels; /* label ids, as named.references */
    /* every goto * goes through one block: SPEC-vir.md's ibr */
    Label dispatch;
    Value dispatch_address; /* the slot holding where to */
    bool terminated = false;
    bool musttail = false;
    /* (its convention may be Microsoft's where the target's is not) */
    bool parameters_extended = false;
    bool returns_again = false; /* it calls __builtin_setjmp */
    bool allocation = false;
    uint32_t exit_hook = 0, hooked = 0;
    void hook(uint32_t symbol, uint32_t self);
    bool x86_64 = false;
    bool aapcs_list = false;
    /* Windows x64: every signature, the function's and its calls', is Microsoft's */
    bool microsoft = false;
    bool signed_wraps = false; /* -fwrapv */
    /* offsets_into_symbols' (the question is the code generator's, which not every program with a builder has) */
    cc::Unit *symbols = nullptr;
    bool (FunctionBuilder::*is_direct)(cc::Unit *, Value, bool) const = nullptr;
    bool comparisons_signal = false;
};

/* marks what only seldom runs in a function as a front end built it (vir/pass/cold-blocks.cpp), for the inliner */
void cold_blocks_mark(vir::Function *f);
/* a block with nothing in it that only jumps on: its predecessors jump on directly */
void empty_blocks_thread(vir::Function *f);

/* the functions a front end built while its analysis was alive, kept until
   the code generator compiles their symbols (a copy each, vir::function_save) */
class PrebuiltFunctions
{
  public:
    /* one per translation unit, freed by destroy */
    static PrebuiltFunctions *create(vir::Target target);
    static void destroy(PrebuiltFunctions *p);
    /* f, built for the front end's symbol s, replaces s's body */
    void add(uint32_t s, const vir::Function *f, const NamedBlocks &named);
    bool unprotected(uint32_t s) const;
    /* NamedBlocks::stays */
    bool stays(uint32_t s) const
    {
        return s < written.size() && (written[s] & 8);
    }
    /* s is written `inline`: larger ones are inlined than of others */
    void inline_written_note(uint32_t s);
    bool inline_written(uint32_t s) const;
    /* vir::inline_cost of s's function, made once when it was added (the
       function does not change); 0 for a symbol with none */
    uint32_t inline_cost(uint32_t s) const
    {
        if (s >= by_symbol.size() || !by_symbol[s])
            return 0;
        return inline_costs[by_symbol[s] - 1];
    }
    /* s's function's cost once it is optimized: UINT32_MAX until it is
       set, by the one thread that measures it, before any reads it */
    uint32_t optimized_cost(uint32_t s) const
    {
        if (s >= by_symbol.size() || !by_symbol[s])
            return UINT32_MAX;
        return optimized_costs[by_symbol[s] - 1];
    }
    /* the functions are to be optimized before they are inlined, each after
       those it calls (virbuild_functions_reduce), so that a caller takes in
       what is left of them.  For a front end whose functions are many, small
       and full of calls: C++'s and Rust's */
    void reduce_note()
    {
        are_reduced = true;
    }
    bool reduces() const
    {
        return are_reduced;
    }
    /* f, s's function reduced, in its place, and its cost */
    void reduced_set(uint32_t s, const vir::Function *f, uint32_t cost);
    void optimized_cost_set(uint32_t s, uint32_t cost)
    {
        optimized_costs[by_symbol[s] - 1] = cost;
    }
    /* vir::expected_time of the same: UINT32_MAX when it is not known */
    uint32_t optimized_time(uint32_t s) const
    {
        if (s >= by_symbol.size() || !by_symbol[s])
            return UINT32_MAX;
        return optimized_times[by_symbol[s] - 1];
    }
    void optimized_time_set(uint32_t s, uint32_t time)
    {
        optimized_times[by_symbol[s] - 1] = time;
    }
    /* whether s's function calls one that returns twice (setjmp): 0 not asked,
       1 no, 2 yes.  Asked by the threads that generate code, each answer the
       same, so a relaxed atomic is enough. */
    uint8_t returns_twice_state(uint32_t s) const
    {
        if (s >= by_symbol.size() || !by_symbol[s])
            return 0;
        return std::atomic_ref<uint8_t>(
                   const_cast<uint8_t &>(returns_twice[by_symbol[s] - 1]))
            .load(std::memory_order_relaxed);
    }
    void returns_twice_set(uint32_t s, uint8_t state) const
    {
        std::atomic_ref<uint8_t>(
            const_cast<uint8_t &>(returns_twice[by_symbol[s] - 1]))
            .store(state, std::memory_order_relaxed);
    }
    /* everything here as bytes; and read in place of what is here: null, or what is wrong */
    void write(common::RecordWriter &stream);
    const char *read(common::RecordReader &stream);
    /* loads s's function into f (the thread's context); false: none */
    bool load(uint32_t s, vir::Function *f) const;
    /* the count of labels s's function names, label k's reference, and
       whether it has a goto * */
    uint32_t label_count(uint32_t s) const;
    uint32_t label_reference(uint32_t s, uint32_t k) const;
    bool dispatches(uint32_t s) const;
    /* a function here is always_inline (AstSymbolFlagAlwaysInline): its
       calls are inlined at -O0 too */
    void always_inline_note()
    {
        always_inline = true;
    }
    bool has_always_inline() const
    {
        return always_inline;
    }
    /* only the functions whose symbol has a nonzero byte in `kept` stay */
    void prune(const common::vector<uint8_t> &kept);
    /* the source locations (the front end's numbers) that -g reads here, appended */
    void locations_append(common::vector<uint32_t> *out) const;
    /* s's debug events (NamedBlocks); null: none, count set */
    const uint32_t *debug_events(uint32_t s, uint32_t &count) const;
    /* -g: what the code generator keeps of s's function beside its VIR, in words of its own
       (codegen/vir/debug-saved.cpp); null: nothing */
    void debug_state_set(uint32_t s, const common::vector<uint32_t> &words);
    const uint32_t *debug_state(uint32_t s) const
    {
        if (s >= debug_starts.size() || !debug_starts[s])
            return nullptr;
        return &debug_words[debug_starts[s] - 1];
    }
    vir::Target target() const
    {
        return unit.target;
    }
    /* the symbols below this have a function or none (find) */
    uint32_t symbol_span() const
    {
        return by_symbol.size();
    }
    /* WebAssembly, where a function symbol has a type, in an import and in
       the table too: the signature (SPEC-vir.md 9's words) of a function
       the unit names and does not define, which VIR has at its calls only.
       Noted by the front end before code is generated. */
    void signature_note(uint32_t s, const uint32_t *words, uint32_t count);
    /* s's signature: its function's, or the one noted; null: neither */
    const uint32_t *signature(uint32_t s) const;
    /* s's function as added, unchanging while code is generated; null: none */
    const vir::Function *find(uint32_t s) const
    {
        if (s >= by_symbol.size() || !by_symbol[s])
            return nullptr;
        return &unit.functions[by_symbol[s] - 1];
    }

  private:
    /* what is here beside the unit's functions, written and read alike */
    template <class Stream> void records(Stream &stream);
    vir::Unit unit{};
    bool always_inline; /* always_inline_note */
    bool are_reduced;   /* reduce_note */
    common::Owned<common::vector<uint8_t>>
        written; /* by symbol: 2 no_stack_protector, 4 inline_written_note, 8 stays */
    common::Owned<common::vector<uint32_t>>
        by_symbol; /* symbol -> function + 1 */
    common::Owned<common::vector<uint32_t>>
        inline_costs; /* by function: vir::inline_cost */
    common::Owned<common::vector<uint32_t>>
        optimized_costs; /* by function: optimized_cost */
    common::Owned<common::vector<uint32_t>>
        optimized_times; /* by function: optimized_time */
    common::Owned<common::vector<uint8_t>>
        returns_twice; /* by function: returns_twice_state */
    /* the functions that name labels: symbol, count, dispatches, then the
       references */
    common::Owned<common::vector<uint32_t>> labels;
    /* the debug events: symbol, count, then the events */
    common::Owned<common::vector<uint32_t>> events;
    /* debug_state: the words, and by symbol where its start, plus 1 */
    common::Owned<common::vector<uint32_t>> debug_words, debug_starts;
    /* signature_note: the words, and per symbol where its start, plus 1 */
    common::Owned<common::vector<uint32_t>> signatures, signature_starts;
    /* prune, of labels or events: entries of a symbol, a count of words and `fixed` - 2 more, then the words */
    static void prune_entries(common::vector<uint32_t> *entries, uint32_t fixed,
                              const common::vector<uint8_t> &kept);
    /* where s's entry starts in labels, plus 1; 0: none */
    uint32_t label_entry(uint32_t s) const;
};

} // namespace codegen::gen

#endif
