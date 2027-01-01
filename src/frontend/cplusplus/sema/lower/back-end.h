/*
 * back-end.h: what sema's lowering asks of the code generator
 * (doc/PLAN-sema.md, "Lowering"): symbols, their data, their functions
 * built as VIR.  With debug-information.h, -g's records, the one place sema
 * meets the back end's unit, which is the C front end's symbol table today
 * (back-end.cpp); a symbol table of the back end's own replaces the two
 * alone.
 */
#pragma once

namespace cc
{
struct Unit;
} // namespace cc

namespace cplusplus::sema
{

/* a symbol of the back end's unit */
class Symbol
{
  public:
    uint32_t reference() const
    {
        return index;
    }

    /* (none's value, in an Optional) */
    Symbol() = default;

  private:
    friend class BackEnd;
    explicit Symbol(uint32_t index) : index(index)
    {
    }
    uint32_t index = 0;
};

/* the address of `symbol`, `addend` bytes on, stored at `offset` of an
   object's bytes */
struct StoredAddress {
    uint32_t offset;
    Symbol symbol;
    int64_t addend;
    /* four bytes, from where the image is loaded (Windows) */
    bool in_image = false;
};

/* an object's bytes as they are made, zeros at first, and the addresses
   stored among them */
struct ObjectData {
    explicit ObjectData(uint32_t size)
    {
        bytes.resize_zeroed(size);
    }
    /* the low `size` bytes of `value` */
    void store_integer(uint32_t offset, uint64_t value, uint32_t size = 8)
    {
        std::array<uint8_t, 8> stored{};
        vbytes_store_u64(stored.data(), value);
        memcpy(&bytes[offset], stored.data(), size);
    }
    void store_address(uint32_t offset, Symbol symbol, int64_t addend = 0)
    {
        addresses.append(
            {.offset = offset, .symbol = symbol, .addend = addend});
    }
    /* the address in the image, in four bytes */
    void store_image_address(uint32_t offset, Symbol symbol)
    {
        addresses.append({.offset = offset,
                          .symbol = symbol,
                          .addend = 0,
                          .in_image = true});
    }

    OwnedArray<uint8_t> bytes;
    OwnedArray<StoredAddress> addresses;
    /* (Windows) what the eight bytes before the object hold the address of */
    Optional<Symbol> before;
};

/* a variable's symbol: global ([basic.link]/4), local to the object
   ([basic.link]/2.2), or an inline variable's ([dcl.inline]/6: one
   address in every unit), weak in a COMDAT group of its own in each unit
   that defines it ([abi:vague]) */
/* (Vague: dropped when nothing here uses it; Instantiated: an explicit
   instantiation's, as weak but kept) */
/* (those with Thread: an object for each thread) */
enum class ObjectLinkage : uint8_t {
    External,
    Internal,
    Vague,
    Instantiated,
    ExternalThread,
    InternalThread,
    VagueThread,
    InstantiatedThread
};

constexpr bool is_per_thread(ObjectLinkage linkage)
{
    return linkage >= ObjectLinkage::ExternalThread;
}

/* `linkage`, of an object for each thread */
constexpr ObjectLinkage per_thread(ObjectLinkage linkage)
{
    switch (linkage) {
    case ObjectLinkage::External:
        return ObjectLinkage::ExternalThread;
    case ObjectLinkage::Internal:
        return ObjectLinkage::InternalThread;
    case ObjectLinkage::Vague:
        return ObjectLinkage::VagueThread;
    case ObjectLinkage::Instantiated:
        return ObjectLinkage::InstantiatedThread;
    default:
        return linkage;
    }
}

constexpr bool is_vague(ObjectLinkage linkage)
{
    return linkage == ObjectLinkage::Vague ||
           linkage == ObjectLinkage::VagueThread;
}

class BackEnd final : public codegen::gen::LaneTables
{
  public:
    explicit BackEnd(cc::Unit &unit) : unit(unit)
    {
    }
    vir::Target target() const;
    /* the widest vector register the function uses, and the widest with
       integer instructions, in bytes (x86-64: 0 without SSE2) */
    struct VectorRegisters {
        uint32_t bytes = 16;
        uint32_t integer_bytes = 16;
        /* pshufb is there */
        bool byte_shuffle = false;
        /* WebAssembly with simd128 */
        bool is_wasm = false;
    };
    VectorRegisters vector_registers(Symbol function);
    uint32_t constant_words(const uint32_t *words, uint32_t count) override;
    bool has_x86_feature(Symbol function, const char *name);
    /* -ffp-contract is not off; the function's target has a fused
       multiply-add */
    bool contracts_products() const;
    bool fuses_products(Symbol function);
    /* what the translation unit lacks to call this builtin; none: nothing */
    Optional<const char *>
    wasm_feature_missing(const frontend::WasmBuiltin &row) const;
    bool has_wasm_atomics() const;
    /* what __builtin_cpu_supports or _is of `name` reads: a bit, or a
       value, of word `word` of the run-time library's table ("": none) */
    struct CpuQuery {
        const char *table;
        int word;
        int value;
    };
    Optional<CpuQuery> x86_cpu_query(const char *name, bool is);
    /* a builtin that is x86-64 code of the back end's: the code
       FunctionBuilder::stencil() takes, the operands it reads from its
       block (the others are constants in it), and the one operator it
       is, if it is one; none: the back end has no such builtin */
    struct Stencil {
        const char *name = "";
        ::codegen::X86StencilCode code;
        uint32_t in_block = 0;
        ::codegen::X86Operator op;
    };
    /* a vector of `lanes`, or 0, a scalar; none: void */
    struct InstructionType {
        Optional<codegen::gen::Scalar> lane;
        uint32_t lanes = 0;
        /* the lanes are _Float16s (`lane` their size's) */
        bool half = false;
    };
    struct InstructionOperand {
        InstructionType type;
        Optional<int64_t> constant;
    };
    Optional<Stencil> stencil(const char *name, InstructionType result,
                              const OwnedArray<InstructionOperand> &operands,
                              Symbol function);
    /* ... of an elementwise builtin of `count` operands, the first of `type` */
    Optional<Stencil> generic_stencil(const char *name, InstructionType type,
                                      uint32_t count, Symbol function);
    bool windows() const;
    /* Windows x64's calling convention (arm64's is AAPCS64) */
    bool microsoft_convention() const;
    /* [basic.stc.thread]: the run-time support of thread_local variables is
       the Itanium ABI's, not Windows' */
    bool thread_runtime() const;
    /* [impl.clang] ... on Darwin: a thread_local variable of external
       linkage is known to other units by its wrapper alone, the destructors
       are registered with dyld, and the wrappers keep the registers of
       cxx_fast_tlscc */
    bool hides_thread_objects() const;
    const char *thread_exit_function() const;
    void thread_wrapper(Symbol function);
    /* [basic.stc.thread]: the address of this thread's `object`, `defined`
       here or in another translation unit */
    codegen::gen::Value thread_address(Symbol object, bool defined,
                                       codegen::gen::FunctionBuilder &b) const;
    /* -frtti (clang's default): type_info objects, which the virtual
       tables point to ([abi:rtti]) */
    bool rtti() const;
    /* [except]: exceptions unwind through this unit's functions */
    bool exceptions() const;
    /* -fno-exceptions, -fignore-exceptions, WebAssembly without
       -fwasm-exceptions: nothing throws into a try block of this unit */
    bool exceptions_are_ignored() const;
    /* -fmerge-all-constants: a constant object of automatic storage duration
       need not have an address of its own */
    bool merges_constants() const;
    /* -fstack-protector, -strong or -all */
    bool protects_stack() const;
    /* ... on Darwin: a variable that is an array of any type is a buffer */
    bool guards_any_array() const;
    /* -finstrument-functions, -ftrivial-auto-var-init=zero */
    bool instruments_functions() const;
    bool zeroes_variables() const;
    /* -fsanitize=array-bounds, a trap; -fstrict-flex-arrays=N */
    bool checks_array_bounds() const;
    int strict_flexible_arrays() const;
    /* -fwrapv: signed arithmetic wraps round */
    bool signed_wraps() const;
    /* the program reads the floating-point exceptions, or sets the rounding */
    bool reads_floating_environment() const;
    /* -mstrict-align */
    bool aligns_accesses() const;
    /* the personality routine, __cxa_begin_catch and std::terminate */
    struct ExceptionSymbols {
        Symbol personality, begin_catch, terminate;
    };
    ExceptionSymbols exception_symbols();
    /* [basic.link]/4: a function of external linkage, `int name()`,
       defined in this unit; name is its symbol (Mangler) */
    /* (internal: [basic.link]/2.2, a symbol local to the object) */
    Symbol defined_function(const char *name, size_t length, bool internal);
    /* a function of external linkage defined in another translation unit
       ([basic.link]/2.1) */
    Symbol declared_function(const char *name, size_t length);
    /* the C library's function `name`, by the name it has on the target */
    Symbol library_function(std::string_view name);
    /* [ext:gnu_asm_labels]: `name` is the object file's, as it is: without
       the underscore Apple's names begin with */
    void assembler_name(Symbol symbol, std::string_view name);
    /* [dcl.inline]/6: an inline function of external linkage defined in
       this unit, as in every unit that uses it: weak, in a COMDAT group of
       its own ([abi:vague]) */
    Symbol inline_function(const char *name, size_t length,
                           bool internal = false);
    /* [temp.explicit]/2: an explicit instantiation definition's function:
       weak and in a COMDAT group as an inline one, but emitted whether
       used or not (clang's weak_odr, [abi:vague]) */
    Symbol explicitly_instantiated_function(const char *name, size_t length);
    /* [ext:gnu_labels_as_values], [ext:gnu_asm_statements]: a label of the function
       built next, `name`, and its address's symbol */
    uint32_t label(const char *name, size_t length);
    Symbol label_address(uint32_t label);
    /* [ext:gnu_asm_statements]: an asm statement as the code generator prints it: its
       template, its operands (the outputs first), what it clobbers and the
       labels it may go to; its number, which VIR's instruction names */
    struct AssemblyOperand {
        CheckedSpan<const char> name, constraint;
        /* what a register or memory operand is named by: its size */
        codegen::gen::Scalar scalar = codegen::gen::Scalar::I64;
        /* ... or a vector of 16 bytes */
        bool vector = false;
    };
    struct AssemblyText {
        CheckedSpan<const char> text;
        bool volatile_ = false, inline_ = false, extended = false;
        uint32_t outputs = 0;
    };
    uint32_t assembly(const AssemblyText &text,
                      const OwnedArray<AssemblyOperand> &operands,
                      const OwnedArray<CheckedSpan<const char>> &clobbers,
                      const OwnedArray<uint32_t> &labels);
    /* a memory operand at `address` is printed without a register */
    bool asm_address_is_direct(const codegen::gen::FunctionBuilder &b,
                               codegen::gen::Value address, bool names_r12);
    /* [dcl.asm]: assembled with the translation unit */
    void file_assembly(CheckedSpan<const char> text);
    /* the function's result is a 32-bit integer: the ABI leaves the upper
       half of its register unspecified */
    void returns_int32(Symbol function);
    /* -Wframe-larger-than=: whether it is asked for, and then where a
       function's warning is (the diagnostic engine's location) and its name */
    bool warns_of_frames() const;
    void frame_site(Symbol function, uint32_t location, std::string_view name);
    /* its body, built as VIR */
    void function_body(Symbol function, const vir::Function &body,
                       const codegen::gen::NamedBlocks &named);
    /* [basic.link]/4: a variable of external linkage defined in this
       unit, held in `scalar` (an int, a float or double, or a pointer of
       null value), of value `value`, a value of the model
       ([dcl.init]/12, [basic.start.static]/2: zero when it has no
       initializer); `read_only`: of a const type */
    Symbol defined_object(const char *name, size_t length,
                          codegen::gen::Scalar scalar, int64_t value,
                          bool read_only, ObjectLinkage linkage);
    /* a static local ([stmt.dcl]/3): kept even if nothing reads it, as its
       function is */
    void keep(Symbol object);
    /* ... of a function that may be dropped: when `function` is emitted */
    void keep_with(Symbol object, Symbol function);
    /* [ext:gnu_attributes]: weak; a visibility other than default; the
       section it is placed in; the instructions a function may use; run
       before main (`first`), after it (`last`), of `priority` (0: the
       default) */
    void weak(Symbol symbol);
    /* arm64: a function that takes or returns an SVE value */
    void variant_pcs(Symbol symbol);
    /* [ext:microsoft_declspec]: one of its definitions is kept */
    void selectany(Symbol symbol);
    void imported(Symbol symbol);
    void visibility(Symbol symbol, const char *name);
    void section(Symbol symbol, const char *name, size_t length);
    /* a call of `function` that is left when its code is made is an error, or
       a warning, that says `message` */
    void call_diagnosed(Symbol function, bool is_warning,
                        std::string_view message);
    /* WebAssembly's names of a function outside the module; null: unsaid */
    void wasm_names(Symbol function, std::string_view import_module,
                    std::string_view import_name, std::string_view export_name);
    /* `symbol` is another name of the one named `name` */
    void alias(Symbol symbol, const char *name, size_t length, bool is_ifunc);
    void target_features(Symbol function, const char *features, size_t length);
    /* a call of `function` is replaced by its body at every level, or at
       none */
    void always_inline(Symbol function);
    /* a call of `function` is inlined up to the size an `inline` function's is */
    void inline_written(Symbol function);
    /* [ext:gnu_attributes]: the function's calls and definition keep
       `convention`'s registers */
    void preserve(Symbol function, CallingConvention convention);
    /* WebAssembly, where a function's symbol has its type: the signature of
       a function the unit names and does not define (elsewhere: nothing) */
    void signature_note(Symbol function, codegen::gen::Signature &signature);
    /* `member` is kept or dropped with the COMDAT group of `name`'s (ELF) */
    void in_group(Symbol member, const char *name, size_t length);
    /* COMDAT groups may hold a function of this unit alone and its entry in
       the table of those run before main */
    bool elf() const;
    /* [impl.clang]: at -O0 a defined object the program names is emitted,
       though the code does not refer to it */
    void named(Symbol object);
    bool is_unoptimized() const;
    /* -fstrict-aliasing */
    bool strict_aliasing() const;
    /* [intro.progress]/1 is made use of: not with -fno-finite-loops */
    bool finite_loops() const;
    /* -fvisibility=, -fvisibility-inlines-hidden */
    SymbolVisibility default_visibility() const;
    bool hides_inlines() const;
    /* its calls inlined nowhere; a call of it returns again; its calls, or
       those in it, are never jumps; --gc-sections keeps it (the
       SymbolRequest of each) */
    void requests(Symbol symbol, const SymbolAttributes &asked);
    void thread_model(Symbol object, ThreadModel model);
    void run_at(Symbol function, bool first, bool last, uint32_t priority);
    /* those of `functions` that the program's start runs, in this order */
    void run_in_order(const OwnedArray<Symbol> &functions);
    /* the symbols whose addresses `function`'s body takes, a call's callee
       among them; none for one without a body */
    OwnedArray<Symbol> names_in(Symbol function);
    /* a variable of `size` bytes and `alignment` defined in another
       translation unit */
    Symbol declared_bytes(const char *name, size_t length, uint64_t size,
                          uint32_t alignment, bool thread = false);
    /* a function another translation unit may define: its address is null
       if none does */
    Symbol weak_function(const char *name, size_t length);
    /* a variable of `size` bytes and `alignment`, in read-only memory when
       `constant`: zeros, until contents() gives it its bytes and the
       addresses stored in it (after its symbol: they may be its own) */
    Symbol object(const char *name, size_t length, uint64_t size,
                  uint32_t alignment, bool constant, ObjectLinkage linkage);
    /* [dcl.align]: `object` aligned to `alignment` bytes */
    void align(Symbol object, uint32_t alignment);
    void contents(Symbol object, CheckedSpan<const uint8_t> bytes,
                  CheckedSpan<const StoredAddress> addresses);
    void contents(Symbol object, const ObjectData &data);
    /* read-only `data`, `alignment`: global, or (`vague`) in each unit that
       needs it, one kept ([abi:vague]); `internal`: local to the object;
       `kept`: also when nothing here refers to it */
    Symbol defined_data(const OwnedBuffer &name, const ObjectData &data,
                        uint32_t alignment, ObjectLinkage linkage,
                        bool kept = false);
    /* a variable initialized with `data` */
    Symbol defined_contents(const char *name, size_t length,
                            const ObjectData &data, uint32_t alignment,
                            bool constant, ObjectLinkage linkage,
                            bool kept = false);
    /* [lex.string]: a string-literal's object of `count` code units of
       `size` bytes each, the '\0' included, not named: one with the same
       bytes may be the same object (/13) */
    Symbol string_literal(const uint8_t *bytes, uint32_t count, uint8_t size);
    /* a function `void name()` local to the object file, that the
       program's start runs ([basic.start.dynamic]/5) */
    Symbol start_function(const char *name, size_t length,
                          bool internal = true);
    /* a variable of external linkage defined in another translation unit */
    Symbol declared_object(const char *name, size_t length,
                           codegen::gen::Scalar scalar);

  private:
    Optional<Stencil> coded(const ::codegen::X86BuiltinCall &call,
                            Symbol function);
    friend class DebugInformation;
    void raw_data(uint32_t symbol, CheckedSpan<const uint8_t> bytes,
                  CheckedSpan<const StoredAddress> addresses,
                  Optional<Symbol> before = none_value);
    struct ConstantWords {
        std::array<uint32_t, 16> words{};
        uint32_t count = 0;
        uint32_t symbol = 0;
    };
    cc::Unit &unit;
    OwnedArray<ConstantWords> constant_vectors;
    /* raw_data's, for the unit to copy */
    OwnedArray<cc::RawRelocation> relocations;
};

} // namespace cplusplus::sema
