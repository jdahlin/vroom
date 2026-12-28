/*
 * WebAssembly lowering: one VIR instruction as text.  An operand is pushed
 * (a constant as itself, one only read here by its own instruction, see
 * expression.cpp, another value from its local), the operation runs on the
 * operand stack, the result goes to the value's local.
 */
#include "lowering-internal.h"

#include <stdio.h>
#include <string_view>

namespace codegen::wasm
{

/* the code ends `bytes` earlier; a line-table row of what was there is now
   the row of what comes instead */
VPRIV void code_shorten(Lowering *lowering, size_t bytes)
{
    common::Buffer *out = lowering->out;
    common::vector<CodegenDebugRow> &rows = lowering->context->debug_rows;

    out->n -= bytes;
    for (uint32_t r = rows.size(); r && rows[r - 1].record_index > out->n; r--)
        rows[r - 1].record_index = static_cast<uint32_t>(out->n);
}

/* takes `text` off the end of the code, if it ends so */
VPRIV bool code_drop(Lowering *lowering, std::string_view text)
{
    common::Buffer *out = lowering->out;

    if (out->n < text.size() ||
        memcmp(out->p + out->n - text.size(), text.data(), text.size()) != 0)
        return false;
    code_shorten(lowering, text.size());
    while (!lowering->local_lines.empty() &&
           lowering->local_lines.back().start >= out->n)
        lowering->local_lines.pop_back();
    return true;
}

VPRIV void line(Lowering *lowering, const char *text)
{
    common::Buffer *out = lowering->out;

    if (line_combine(lowering, text))
        return;
    common::vtext_char_append(out, '\t');
    common::vtext_string_append(out, text);
    common::vtext_char_append(out, '\n');
}

VPRIV void line_unsigned(Lowering *lowering, const char *text, uint64_t n)
{
    common::Buffer *out = lowering->out;

    local_line_record(lowering, text, n);
    common::vtext_char_append(out, '\t');
    common::vtext_string_append(out, text);
    common::vtext_char_append(out, '\t');
    common::vtext_unsigned_append(out, n);
    common::vtext_char_append(out, '\n');
}

static void computation_lower(Lowering *lowering, uint32_t value);

/* "\tTYPE.OPERATION\n" */
static void typed(Lowering *lowering, char letter, const char *operation)
{
    std::array<char, 48> text{};

    snprintf(text.data(), text.size(), "%s.%s", letter_name(letter), operation);
    line(lowering, text.data());
}

VPRIV void integer_constant(Lowering *lowering, char letter, int64_t value)
{
    common::Buffer *out = lowering->out;

    common::vtext_char_append(out, '\t');
    common::vtext_string_append(out, letter_name(letter));
    common::vtext_string_append(out, ".const\t");
    if (letter == 'i')
        value = static_cast<int32_t>(value);
    common::vtext_signed_append(out, value);
    common::vtext_char_append(out, '\n');
}

VPRIV const char *address_type(const Lowering *lowering)
{
    if (lowering->is_32)
        return "i32";
    return "i64";
}

VPRIV void address_add(Lowering *lowering)
{
    if (lowering->is_32)
        line(lowering, "i32.add");
    else
        line(lowering, "i64.add");
}

/* the integer on the stack made one of type `letter`, from the other */
static void integer_convert(Lowering *lowering, char letter, bool is_signed)
{
    if (letter == 'i')
        line(lowering, "i32.wrap_i64");
    else if (is_signed)
        line(lowering, "i64.extend_i32_s");
    else
        line(lowering, "i64.extend_i32_u");
}

VPRIV void address_constant(Lowering *lowering, int64_t value)
{
    integer_constant(lowering, address_letter(lowering), value);
}

/* An address is a 64-bit value in VIR; wasm32 narrows it where WebAssembly
   takes an address and widens what WebAssembly gives as one. */
VPRIV void address_narrow(Lowering *lowering)
{
    if (lowering->is_32)
        line(lowering, "i32.wrap_i64");
}

VPRIV void address_widen(Lowering *lowering)
{
    if (lowering->is_32)
        line(lowering, "i64.extend_i32_u");
}

VPRIV void address_push(Lowering *lowering, uint32_t value)
{
    if (lowering->is_32)
        low_push(lowering, value);
    else
        value_push(lowering, value);
}

VPRIV uint32_t local_new(Lowering *lowering, char letter)
{
    lowering->local_types.push_back(letter);
    return lowering->parameter_count + lowering->local_types.size() - 1;
}

VPRIV bool reference_is_function(const Lowering *lowering, uint32_t reference)
{
    switch (CODEGEN_REFERENCE_KIND(reference)) {
    case CodegenReferenceSymbol:
        return SymbolInfo::of(lowering->unit,
                              CODEGEN_REFERENCE_INDEX(reference), false)
                   .kind == cc::AstSymbolFunction;
    case CodegenReferenceName:
        return reference !=
               CODEGEN_FIXED_REFERENCE(CodegenLibraryStackChkGuard);
    default:
        return false;
    }
}

/* a thread-local's address: with threads (-pthread) its place in the
   thread's copy, at __tls_base; without, plain data's */
static bool has_threads(const Lowering *lowering)
{
    return (lowering->features & ::wasm::FeatureAtomics) != 0;
}

/* one of the linker's globals: __tls_base, set by each thread, or a constant
   (the size and alignment of a thread's variables, the bases above) */
VPRIV void thread_global_declare(Lowering *lowering, const char *name)
{
    const bool is_base = !strcmp(name, "__tls_base");
    const char *type = "";

    if (lowering->is_32 && is_base)
        type = ", i32";
    else if (lowering->is_32)
        type = ", i32, immutable";
    else if (is_base)
        type = ", i64";
    else
        type = ", i64, immutable";
    declaration_add(lowering, "\t.globaltype\t", name, type);
}

/* How code reaches a symbol.  In a module at an address the loader chooses
   (-fPIC, -fpie): what the module defines is so far above __memory_base, a
   function's place in the table above __table_base; what another module may
   define is an imported global's value, GOT.mem's or GOT.func's. */
enum class Reach : uint8_t {
    Constant,
    MemoryBase,
    TableBase,
    Got,
    Thread,
    GotThread
};

static bool is_position_independent(const Lowering *lowering)
{
    return lowering->unit->o->pic != 0;
}

/* before the symbol's name, and after it */
static void symbol_begin(Lowering *lowering, Reach reach)
{
    const char *base = nullptr;

    switch (reach) {
    case Reach::Got:
    case Reach::GotThread:
        common::vtext_string_append(lowering->out, "\tglobal.get\t");
        return;
    case Reach::MemoryBase:
        base = "__memory_base";
        break;
    case Reach::TableBase:
        base = "__table_base";
        break;
    case Reach::Thread:
        base = "__tls_base";
        break;
    case Reach::Constant:
        break;
    }
    if (base) {
        thread_global_declare(lowering, base);
        common::buffer_format_append(lowering->out, "\tglobal.get\t%s\n", base);
    }
    common::buffer_format_append(lowering->out, "\t%s.const\t",
                                 address_type(lowering));
}

static void symbol_end(Lowering *lowering, Reach reach, int64_t offset = 0)
{
    static constexpr std::array<const char *, 6> relocations = {
        "", "@MBREL", "@TBREL", "@GOT", "@TLSREL", "@GOT@TLS"};

    common::buffer_format_append(lowering->out, "%s",
                                 relocations[std::to_underlying(reach)]);
    if (offset)
        common::buffer_format_append(lowering->out, "%+lld",
                                     static_cast<long long>(offset));
    common::vtext_char_append(lowering->out, '\n');
    if (reach == Reach::MemoryBase || reach == Reach::TableBase ||
        reach == Reach::Thread)
        address_add(lowering);
}

VPRIV void thread_local_push(Lowering *lowering, uint32_t reference)
{
    const bool is_got = is_position_independent(lowering) &&
                        codegen_symbol_needs_got(lowering->unit, reference);
    Reach reach = Reach::Constant;

    if (has_threads(lowering) && is_got)
        reach = Reach::GotThread;
    else if (has_threads(lowering))
        reach = Reach::Thread;
    else if (is_got)
        reach = Reach::Got;
    else if (is_position_independent(lowering))
        reach = Reach::MemoryBase;
    symbol_begin(lowering, reach);
    codegen_reference_name_append(lowering->unit, lowering->out, reference);
    symbol_end(lowering, reach);
}

/* (one of another module's) */
VPRIV void library_thread_local_push(Lowering *lowering, const char *name)
{
    Reach reach = Reach::Constant;

    if (has_threads(lowering) && is_position_independent(lowering))
        reach = Reach::GotThread;
    else if (has_threads(lowering))
        reach = Reach::Thread;
    else if (is_position_independent(lowering))
        reach = Reach::Got;
    symbol_begin(lowering, reach);
    common::vtext_string_append(lowering->out, name);
    symbol_end(lowering, reach);
}

/* the address of data the library defines */
VPRIV void library_data_push(Lowering *lowering, const char *name)
{
    Reach reach = Reach::Constant;

    if (is_position_independent(lowering))
        reach = Reach::Got;
    symbol_begin(lowering, reach);
    common::vtext_string_append(lowering->out, name);
    symbol_end(lowering, reach);
}

/* the address of the unit's own data with this label and number */
VPRIV void label_push(Lowering *lowering, const char *label, uint32_t number)
{
    Reach reach = Reach::Constant;

    if (is_position_independent(lowering))
        reach = Reach::MemoryBase;
    symbol_begin(lowering, reach);
    common::buffer_format_append(lowering->out, "%s%u", label, number);
    symbol_end(lowering, reach);
}

/* a float constant: a hexadecimal literal, which the assembler reads back
   exactly; a NaN from its bits */
static void float_constant(Lowering *lowering, bool is_double, uint64_t bits)
{
    common::Buffer *out = lowering->out;
    double value = 0;

    if (is_double) {
        memcpy(&value, &bits, 8);
    } else {
        float narrow = 0;
        auto low = static_cast<uint32_t>(bits);
        memcpy(&narrow, &low, 4);
        value = narrow;
    }
    if (value != value) {
        if (is_double)
            common::buffer_format_append(
                out, "\ti64.const\t%lld\n\tf64.reinterpret_i64\n",
                static_cast<long long>(bits));
        else
            common::buffer_format_append(
                out, "\ti32.const\t%d\n\tf32.reinterpret_i32\n",
                static_cast<int32_t>(bits));
        return;
    }
    const char *type = "f32";
    if (is_double)
        type = "f64";
    if (value - value != 0 && value < 0)
        common::buffer_format_append(out, "\t%s.const\t-infinity\n", type);
    else if (value - value != 0)
        common::buffer_format_append(out, "\t%s.const\tinfinity\n", type);
    else
        common::buffer_format_append(out, "\t%s.const\t%a\n", type, value);
}

VPRIV void local_get(Lowering *lowering, uint32_t value)
{
    std::array<char, 32> set{};
    const uint32_t local = lowering->locals[value];

    if (local == UINT32_MAX)
        fail(lowering, "a value without a local");
    /* (read right after it was written) */
    const int n = snprintf(set.data(), set.size(), "\tlocal.set\t%u\n", local);
    if (!code_drop(lowering, {set.data(), static_cast<size_t>(n)}))
        line_unsigned(lowering, "local.get", local);
    else if (!lowering->read_once[value])
        line_unsigned(lowering, "local.tee", local);
}

VPRIV void local_set(Lowering *lowering, uint32_t value)
{
    if (lowering->locals[value] == UINT32_MAX)
        fail(lowering, "a result without a local");
    line_unsigned(lowering, "local.set", lowering->locals[value]);
}

static char letter_of(const Lowering *lowering, uint32_t value);

static bool is_short_pointer(const Lowering *lowering, uint32_t value)
{
    return lowering->is_32 &&
           lowering->function->insns[value].type == vir::Type::Ptr;
}

VPRIV void value_push(Lowering *lowering, uint32_t value)
{
    const vir::Function *f = lowering->function;
    const vir::Insn *in = &f->insns[value];
    common::Buffer *out = lowering->out;

    switch (in->op) {
    case vir::Op::Iconst:
        integer_constant(
            lowering, type_letter(lowering, in->type),
            static_cast<int64_t>(in->b | static_cast<uint64_t>(in->c) << 32));
        return;
    case vir::Op::Fconst:
        float_constant(lowering, in->type == vir::Type::F64,
                       in->b | static_cast<uint64_t>(in->c) << 32);
        return;
    case vir::Op::Symaddr: {
        auto addend =
            static_cast<int64_t>(in->b | static_cast<uint64_t>(in->c) << 32);
        uint32_t kind = CODEGEN_REFERENCE_KIND(in->a);

        if (kind >= CodegenReferenceTlsLe)
            fail(lowering, "a thread-local reference");
        const bool is_function = reference_is_function(lowering, in->a);
        if (is_function) {
            if (addend)
                fail(lowering, "a function's address with an offset");
            function_reference_declare(lowering, in->a);
        }
        Reach reach = Reach::Constant;
        if (is_position_independent(lowering) &&
            codegen_symbol_needs_got(lowering->unit, in->a))
            reach = Reach::Got;
        else if (is_position_independent(lowering) && is_function)
            reach = Reach::TableBase;
        else if (is_position_independent(lowering))
            reach = Reach::MemoryBase;
        symbol_begin(lowering, reach);
        codegen_reference_name_append(lowering->unit, out, in->a);
        if (reach == Reach::Got)
            symbol_end(lowering, reach);
        else
            symbol_end(lowering, reach, addend);
        if (reach == Reach::Got && addend) {
            address_constant(lowering, addend);
            address_add(lowering);
        }
        address_widen(lowering);
        return;
    }
    case vir::Op::Slotaddr: {
        int64_t offset =
            static_cast<int64_t>(lowering->frame_bytes) +
            lowering->slot_offsets[in->a] +
            static_cast<int64_t>(in->b | static_cast<uint64_t>(in->c) << 32);

        line_unsigned(lowering, "local.get", lowering->frame_local);
        if (offset) {
            address_constant(lowering, offset);
            typed(lowering, address_letter(lowering), "add");
        }
        address_widen(lowering);
        return;
    }
    case vir::Op::Labeladdr:
        integer_constant(lowering, 'l', in->a);
        return;
    default:
        break;
    }
    if (in->op == vir::Op::Vconst && lowering->has_simd) {
        simd_push(lowering, in);
        return;
    }
    if (is_parameter(lowering, in)) {
        parameter_push(lowering, in, letter_of(lowering, value));
    } else if (is_short_pointer(lowering, value)) {
        low_push(lowering, value);
        address_widen(lowering);
    } else if (lowering->place[value] != value) {
        const uint32_t outer = debug_row_enter(lowering, value);
        computation_lower(lowering, value);
        debug_row_leave(lowering, outer);
    } else {
        local_get(lowering, value);
        if (lowering->short_fit[value] & FitUnsigned)
            line(lowering, "i64.extend_i32_u");
        else if (lowering->short_fit[value])
            line(lowering, "i64.extend_i32_s");
    }
}

VPRIV void value_pop(Lowering *lowering, uint32_t value)
{
    if (is_short_pointer(lowering, value))
        address_narrow(lowering);
    else if (lowering->short_fit[value])
        line(lowering, "i32.wrap_i64");
    local_set(lowering, value);
}

static char letter_of(const Lowering *lowering, uint32_t value)
{
    char letter = type_letter(lowering, lowering->function->insns[value].type);

    if (!letter)
        // const_cast: fail() writes the reason and does not return
        fail(const_cast<Lowering *>(lowering),
             "a value of no WebAssembly type");
    return letter;
}

/* value as an i32 that is nonzero when it is */
VPRIV void condition_push(Lowering *lowering, uint32_t value)
{
    value_push(lowering, value);
    if (letter_of(lowering, value) == 'l') {
        line(lowering, "i64.eqz");
        line(lowering, "i32.eqz");
    }
    condition_shorten(lowering);
}

/* the two operands of a binary operation, then it */
static void binary(Lowering *lowering, const vir::Insn *in,
                   const char *operation)
{
    value_push(lowering, in->a);
    value_push(lowering, in->b);
    typed(lowering, letter_of(lowering, in->a), operation);
}

/* a shift's or rotate's count b as the type of a */
static void shift(Lowering *lowering, const vir::Insn *in,
                  const char *operation)
{
    char letter = letter_of(lowering, in->a),
         count = letter_of(lowering, in->b);

    value_push(lowering, in->a);
    value_push(lowering, in->b);
    if (letter == 'l' && count == 'i')
        line(lowering, "i64.extend_i32_u");
    else if (letter == 'i' && count == 'l')
        line(lowering, "i32.wrap_i64");
    typed(lowering, letter, operation);
}

static void unary(Lowering *lowering, const vir::Insn *in,
                  const char *operation)
{
    value_push(lowering, in->a);
    typed(lowering, type_letter(lowering, in->type), operation);
}

/* the value on the stack, of type letter, extended from its low `bytes` */
VPRIV void extend(Lowering *lowering, char letter, uint32_t bytes,
                  bool is_signed)
{
    const uint32_t width = 1u << letter_log2(letter);

    if (bytes >= width)
        return;
    if (!is_signed) {
        integer_constant(lowering, letter,
                         static_cast<int64_t>((uint64_t{1} << 8 * bytes) - 1));
        typed(lowering, letter, "and");
        return;
    }
    if (lowering->features & ::wasm::FeatureSignExt) {
        const char *operation = "extend32_s";
        if (bytes == 1)
            operation = "extend8_s";
        else if (bytes == 2)
            operation = "extend16_s";
        typed(lowering, letter, operation);
        return;
    }
    integer_constant(lowering, letter, 8 * (width - bytes));
    typed(lowering, letter, "shl");
    integer_constant(lowering, letter, 8 * (width - bytes));
    typed(lowering, letter, "shr_s");
}

static void extension_lower(Lowering *lowering, const vir::Insn *in)
{
    char from = letter_of(lowering, in->a),
         to = type_letter(lowering, in->type);
    const uint32_t bytes = 1u << (in->flags & 3);
    const bool is_signed = (in->flags & vir::VirInsnFlagMs) != 0;

    if (from == 'l' && to == 'i') {
        low_push(lowering, in->a);
        extend(lowering, 'i', bytes, is_signed);
    } else if (from == 'i' && to == 'l') {
        value_push(lowering, in->a);
        extend(lowering, 'i', bytes, is_signed);
        integer_convert(lowering, 'l', is_signed);
    } else {
        value_push(lowering, in->a);
        extend(lowering, to, bytes, is_signed);
    }
}

static void memory_operand(Lowering *lowering, const char *type,
                           const char *operation, uint32_t width_log2,
                           uint32_t align_log2, uint32_t offset)
{
    common::buffer_format_append(lowering->out, "\t%s.%s\t%u:p2align=%u\n",
                                 type, operation, offset,
                                 std::min(width_log2, align_log2));
}

/* the local of the slot an __externref_t is loaded from or stored in: no
   memory holds a reference, so the front end lets nothing else be done with
   its address */
static uint32_t reference_local(Lowering *lowering, uint32_t address)
{
    const vir::Insn *in = &lowering->function->insns[address];

    if (in->op != vir::Op::Slotaddr || in->b || in->c)
        fail(lowering, "an __externref_t in memory");
    uint32_t &local = lowering->slot_references[in->a];
    if (local == UINT32_MAX)
        local = local_new(lowering, 'e');
    return local;
}

VPRIV void load_lower(Lowering *lowering, const vir::Insn *in, char letter)
{
    static constexpr std::array<const char *, 4> narrow_signed = {
        "load8_s", "load16_s", "load32_s", "load"};
    static constexpr std::array<const char *, 4> narrow_unsigned = {
        "load8_u", "load16_u", "load32_u", "load"};
    uint32_t width = in->flags & 3;
    const uint32_t align = (in->flags >> 4) & 15;
    const bool is_signed = (in->flags & vir::VirInsnFlagMs) != 0;
    const char *operation = "load";

    if (!letter)
        fail(lowering, "a load of no WebAssembly type");
    if (letter == 'e') {
        line_unsigned(lowering, "local.get", reference_local(lowering, in->a));
        return;
    }
    const uint32_t offset = access_address_push(lowering, in->a);
    if (letter == 'i' || letter == 'l') {
        const uint32_t full = letter_log2(letter);

        if (in->type == vir::Type::Ptr)
            width = letter_log2(address_letter(lowering));
        if (width < full)
            operation = narrow_unsigned[width];
        else
            width = full;
        if (width < full && is_signed)
            operation = narrow_signed[width];
    } else {
        width = letter_log2(letter);
    }
    memory_operand(lowering, letter_name(letter), operation, width, align,
                   offset);
}

static void store_lower(Lowering *lowering, const vir::Insn *in)
{
    static constexpr std::array<const char *, 4> narrow = {"store8", "store16",
                                                           "store32", "store"};
    char letter = letter_of(lowering, in->b);
    uint32_t width = in->flags & 3;
    const uint32_t align = (in->flags >> 4) & 15;
    const char *operation = "store";

    if (letter == 'e') {
        value_push(lowering, in->b);
        line_unsigned(lowering, "local.set", reference_local(lowering, in->a));
        return;
    }
    const uint32_t offset = access_address_push(lowering, in->a);
    if (lowering->function->insns[in->b].type == vir::Type::Ptr)
        width = letter_log2(address_letter(lowering));
    if (letter == 'l' && width < 3) {
        letter = 'i';
        low_push(lowering, in->b);
    } else {
        value_push(lowering, in->b);
    }
    if (letter == 'i' || letter == 'l') {
        const uint32_t full = letter_log2(letter);

        if (width < full)
            operation = narrow[width];
        else
            width = full;
    } else {
        width = letter_log2(letter);
    }
    memory_operand(lowering, letter_name(letter), operation, width, align,
                   offset);
}

static void integer_compare(Lowering *lowering, const vir::Insn *in)
{
    static constexpr std::array<const char *, 10> names = {
        "eq",   "ne",   "lt_s", "le_s", "gt_s",
        "ge_s", "lt_u", "le_u", "gt_u", "ge_u"};

    /* (wasm32: an address computed past either end has more than 32 bits;
       what is compared is the address) */
    if (lowering->is_32 &&
        lowering->function->insns[in->a].type == vir::Type::Ptr) {
        address_push(lowering, in->a);
        address_push(lowering, in->b);
        typed(lowering, 'i', names[in->flags & 15]);
        return;
    }
    /* (as unsigned numbers of 32 bits, two that are; as signed ones, which
       are in the same order as unsigned ones of 64 too) */
    uint32_t code = in->flags & 15;
    if (type_letter(lowering, lowering->function->insns[in->a].type) == 'l') {
        const uint8_t fit =
            value_fit(lowering, in->a) & value_fit(lowering, in->b);

        if (fit) {
            if (!(fit & FitSigned) && code >= 2 && code <= 5)
                code += 4;
            low_push(lowering, in->a);
            low_push(lowering, in->b);
            typed(lowering, 'i', names[code]);
            return;
        }
    }
    binary(lowering, in, names[code]);
}

static void float_compare(Lowering *lowering, const vir::Insn *in)
{
    static constexpr std::array<const char *, 6> names = {"eq", "ne", "lt",
                                                          "le", "gt", "ge"};
    char letter = letter_of(lowering, in->a);
    const uint32_t code = in->flags & 15;

    if (code < 6) {
        binary(lowering, in, names[code]);
    } else if (code == 6) { /* unordered: either is not itself */
        value_push(lowering, in->a);
        value_push(lowering, in->a);
        typed(lowering, letter, "ne");
        value_push(lowering, in->b);
        value_push(lowering, in->b);
        typed(lowering, letter, "ne");
        line(lowering, "i32.or");
    } else { /* ordered and not equal */
        binary(lowering, in, "lt");
        binary(lowering, in, "gt");
        line(lowering, "i32.or");
    }
}

static void bitcast_lower(Lowering *lowering, const vir::Insn *in)
{
    char from = letter_of(lowering, in->a),
         to = type_letter(lowering, in->type);

    value_push(lowering, in->a);
    if (from == to)
        return;
    if (from == 'i' && to == 'f')
        line(lowering, "f32.reinterpret_i32");
    else if (from == 'f' && to == 'i')
        line(lowering, "i32.reinterpret_f32");
    else if (from == 'l' && to == 'd')
        line(lowering, "f64.reinterpret_i64");
    else if (from == 'd' && to == 'l')
        line(lowering, "i64.reinterpret_f64");
    else
        fail(lowering, "a bitcast between sizes");
}

/* the float on the stack to an integer: saturating where the target has it,
   else guarded, as clang's, for the instruction traps on a NaN or a value
   out of range (which have no defined result, SPEC-vir.md 7.3) */
VPRIV void float_truncate(Lowering *lowering, char from, char to,
                          bool is_signed)
{
    common::Buffer *out = lowering->out;
    const char *source = letter_name(from), *result = letter_name(to),
               *sign = sign_suffix(is_signed);

    if (lowering->features & ::wasm::FeatureNontrappingFptoint) {
        common::buffer_format_append(out, "\t%s.trunc_sat_%s_%s\n", result,
                                     source, sign);
        return;
    }
    const uint32_t value = local_new(lowering, from);
    uint32_t limit = 32;
    if (to == 'l')
        limit = 64;
    int64_t outside = 0;
    line_unsigned(lowering, "local.tee", value);
    if (is_signed) {
        limit--;
        outside = -static_cast<int64_t>((uint64_t{1} << limit) - 1) - 1;
        typed(lowering, from, "abs");
    }
    common::buffer_format_append(out, "\t%s.const\t0x1p%u\n\t%s.lt\n", source,
                                 limit, source);
    if (!is_signed) {
        line_unsigned(lowering, "local.get", value);
        common::buffer_format_append(
            out, "\t%s.const\t0x0p0\n\t%s.ge\n\ti32.and\n", source, source);
    }
    common::buffer_format_append(out, "\tif\t\t%s\n", result);
    line_unsigned(lowering, "local.get", value);
    common::buffer_format_append(out, "\t%s.trunc_%s_%s\n\telse\n", result,
                                 source, sign);
    integer_constant(lowering, to, outside);
    line(lowering, "end_if");
}

static void float_to_integer(Lowering *lowering, const vir::Insn *in,
                             bool is_signed)
{
    value_push(lowering, in->a);
    float_truncate(lowering, letter_of(lowering, in->a),
                   type_letter(lowering, in->type), is_signed);
}

static void integer_to_float(Lowering *lowering, const vir::Insn *in,
                             bool is_signed)
{
    char from = letter_of(lowering, in->a),
         to = type_letter(lowering, in->type);

    value_push(lowering, in->a);
    common::buffer_format_append(lowering->out, "\t%s.convert_%s_%s\n",
                                 letter_name(to), letter_name(from),
                                 sign_suffix(is_signed));
}

static void byte_swap(Lowering *lowering, const vir::Insn *in)
{
    char letter = letter_of(lowering, in->a);
    common::Buffer *out = lowering->out;

    if (letter == 'i') {
        value_push(lowering, in->a);
        common::vtext_string_append(
            out, "\ti32.const\t-16711936\n\ti32.and\n\ti32.const\t8\n"
                 "\ti32.rotl\n");
        value_push(lowering, in->a);
        common::vtext_string_append(
            out, "\ti32.const\t16711935\n\ti32.and\n\ti32.const\t8\n"
                 "\ti32.rotr\n\ti32.or\n");
        return;
    }
    /* bytes within 16 bits, those within 32, then the halves */
    const uint32_t result = lowering->locals[in - lowering->function->insns];
    value_push(lowering, in->a);
    common::vtext_string_append(
        out, "\ti64.const\t-71777214294589696\n\ti64.and\n\ti64.const\t8\n"
             "\ti64.shr_u\n");
    value_push(lowering, in->a);
    common::vtext_string_append(
        out, "\ti64.const\t71777214294589695\n\ti64.and\n\ti64.const\t8\n"
             "\ti64.shl\n\ti64.or\n");
    line_unsigned(lowering, "local.tee", result);
    common::vtext_string_append(
        out, "\ti64.const\t-281470681808896\n\ti64.and\n\ti64.const\t16\n"
             "\ti64.shr_u\n");
    line_unsigned(lowering, "local.get", result);
    common::vtext_string_append(
        out, "\ti64.const\t281470681808895\n\ti64.and\n\ti64.const\t16\n"
             "\ti64.shl\n\ti64.or\n\ti64.const\t32\n\ti64.rotl\n");
}

/* the high 64 bits of a 128-bit product, from 32-bit halves:
   hi(a*b) = ah*bh + hi32(ah*bl) + hi32(al*bh) + carry, the carry that of
   lo32(ah*bl) + lo32(al*bh) + hi32(al*bl).  Signed: less b where a is
   negative, less a where b is. */
static void multiply_high(Lowering *lowering, const vir::Insn *in,
                          bool is_signed)
{
    const uint32_t cross1 = local_new(lowering, 'l'),
                   cross2 = local_new(lowering, 'l');
    auto half = [&](uint32_t value, bool high) {
        value_push(lowering, value);
        if (high)
            line(lowering, "i64.const\t32\n\ti64.shr_u");
        else
            line(lowering, "i64.const\t4294967295\n\ti64.and");
    };

    half(in->a, true);
    half(in->b, false);
    line(lowering, "i64.mul");
    line_unsigned(lowering, "local.set", cross1);
    half(in->a, false);
    half(in->b, true);
    line(lowering, "i64.mul");
    line_unsigned(lowering, "local.set", cross2);
    /* the carry word */
    half(in->a, false);
    half(in->b, false);
    line(lowering, "i64.mul\n\ti64.const\t32\n\ti64.shr_u");
    line_unsigned(lowering, "local.get", cross1);
    line(lowering, "i64.const\t4294967295\n\ti64.and\n\ti64.add");
    line_unsigned(lowering, "local.get", cross2);
    line(lowering, "i64.const\t4294967295\n\ti64.and\n\ti64.add\n"
                   "\ti64.const\t32\n\ti64.shr_u");
    half(in->a, true);
    half(in->b, true);
    line(lowering, "i64.mul\n\ti64.add");
    line_unsigned(lowering, "local.get", cross1);
    line(lowering, "i64.const\t32\n\ti64.shr_u\n\ti64.add");
    line_unsigned(lowering, "local.get", cross2);
    line(lowering, "i64.const\t32\n\ti64.shr_u\n\ti64.add");
    if (!is_signed)
        return;
    value_push(lowering, in->b);
    value_push(lowering, in->a);
    line(lowering, "i64.const\t63\n\ti64.shr_s\n\ti64.and\n\ti64.sub");
    value_push(lowering, in->a);
    value_push(lowering, in->b);
    line(lowering, "i64.const\t63\n\ti64.shr_s\n\ti64.and\n\ti64.sub");
}

/* The pieces of a copy of `size` bytes, largest first; none: more than eight
   words, or none at all.  The last may overlap the one before it. */
struct CopyPieces {
    struct Piece {
        const char *constant; /* what pushes one of the lanes' bits */
        const char *load;
        const char *store;
        uint32_t offset;
    };
    std::array<Piece, 8> piece;
    uint32_t count = 0;
};

static CopyPieces copy_pieces(const Lowering *lowering, uint64_t size)
{
    CopyPieces pieces = {};
    if (!size || size > 64)
        return pieces;
    struct Width {
        uint32_t bytes;
        const char *constant;
        const char *load;
        const char *store;
    };
    static constexpr std::array<Width, 5> widths = {{
        {.bytes = 16,
         .constant = "i64.const",
         .load = "v128.load",
         .store = "v128.store"},
        {.bytes = 8,
         .constant = "i64.const",
         .load = "i64.load",
         .store = "i64.store"},
        {.bytes = 4,
         .constant = "i32.const",
         .load = "i32.load",
         .store = "i32.store"},
        {.bytes = 2,
         .constant = "i32.const",
         .load = "i32.load16_u",
         .store = "i32.store16"},
        {.bytes = 1,
         .constant = "i32.const",
         .load = "i32.load8_u",
         .store = "i32.store8"},
    }};
    const auto total = static_cast<uint32_t>(size);
    uint32_t done = 0;
    for (const Width &width : widths) {
        if (width.bytes == 16 && !lowering->has_simd)
            continue;
        for (; total - done >= width.bytes; done += width.bytes)
            pieces.piece[pieces.count++] = {.constant = width.constant,
                                            .load = width.load,
                                            .store = width.store,
                                            .offset = done};
        /* (the rest in one that begins before the end of this) */
        if (done && done < total && !std::has_single_bit(total - done) &&
            total - done > width.bytes / 2) {
            pieces.piece[pieces.count++] = {.constant = width.constant,
                                            .load = width.load,
                                            .store = width.store,
                                            .offset = total - width.bytes};
            break;
        }
    }
    return pieces;
}

static void copy_line(Lowering *lowering, const char *operation,
                      uint64_t offset)
{
    common::buffer_format_append(lowering->out, "\t%s\t%llu:p2align=0\n",
                                 operation,
                                 static_cast<unsigned long long>(offset));
}

/* An address that a copy reads `count` times: from the local it is in or
   made one's */
VPRIV CopyAddress copy_address(Lowering *lowering, uint32_t value)
{
    const vir::Insn *in = &lowering->function->insns[value];

    if (lowering->place[value] == value || in->op == vir::Op::Slotaddr ||
        is_parameter(lowering, in)) {
        lowering->read_once[value] = 0;
        return {.value = value};
    }
    CopyAddress made = {.local = local_new(lowering, address_letter(lowering))};
    address_push(lowering, value);
    line_unsigned(lowering, "local.set", made.local);
    return made;
}

static uint64_t copy_address_push(Lowering *lowering, const CopyAddress &from)
{
    if (from.local == UINT32_MAX)
        return from.offset + access_address_push(lowering, from.value);
    line_unsigned(lowering, "local.get", from.local);
    return from.offset;
}

VPRIV bool copy_is_small(const Lowering *lowering, uint64_t size)
{
    return copy_pieces(lowering, size).count != 0;
}

/* a small copy by loads and stores, as clang's: every load before the first
   store, so the two may overlap */
VPRIV void copy_small(Lowering *lowering, const CopyAddress &to,
                      const CopyAddress &from, uint64_t size)
{
    const CopyPieces pieces = copy_pieces(lowering, size);
    std::array<uint64_t, 8> places = {};

    for (uint32_t i = 0; i < pieces.count; i++) {
        const CopyPieces::Piece &piece = pieces.piece[i];
        places[i] = piece.offset + copy_address_push(lowering, to);
        const uint64_t at = copy_address_push(lowering, from);
        copy_line(lowering, piece.load, at + piece.offset);
    }
    for (uint32_t i = pieces.count; i-- > 0;)
        copy_line(lowering, pieces.piece[i].store, places[i]);
}

/* the bytes a copy has, where that is a constant, else 0 */
static uint64_t constant_size(const Lowering *lowering, uint32_t value)
{
    const vir::Insn *in = &lowering->function->insns[value];

    if (in->op != vir::Op::Iconst)
        return 0;
    return in->b | static_cast<uint64_t>(in->c) << 32;
}

/* a small fill with a constant byte: stores.  False: it is none */
static bool fill_small(Lowering *lowering, const vir::Insn *in)
{
    const vir::Insn *byte = &lowering->function->insns[in->b];
    const CopyPieces pieces =
        copy_pieces(lowering, constant_size(lowering, in->c));

    if (byte->op != vir::Op::Iconst || !pieces.count)
        return false;
    const uint64_t bits = uint64_t{0x0101010101010101} * (byte->b & 0xff);
    const CopyAddress to = copy_address(lowering, in->a);
    for (uint32_t i = 0; i < pieces.count; i++) {
        const CopyPieces::Piece &piece = pieces.piece[i];
        const uint64_t offset = piece.offset + copy_address_push(lowering, to);
        auto value = static_cast<int64_t>(bits);
        if (piece.constant[1] == '3') /* (an i32) */
            value = static_cast<int32_t>(bits);
        common::buffer_format_append(lowering->out, "\t%s\t%lld\n",
                                     piece.constant,
                                     static_cast<long long>(value));
        if (piece.store[0] == 'v')
            line(lowering, "i64x2.splat");
        copy_line(lowering, piece.store, offset);
    }
    return true;
}

/* memory.copy and memory.fill, or the library's functions without them */
static void block_operation(Lowering *lowering, const vir::Insn *in,
                            bool is_copy)
{
    const char address = address_letter(lowering);
    const uint64_t size = constant_size(lowering, in->c);

    if (is_copy && copy_is_small(lowering, size)) {
        const CopyAddress to = copy_address(lowering, in->a);
        const CopyAddress from = copy_address(lowering, in->b);
        copy_small(lowering, to, from, size);
        return;
    }
    if (!is_copy && fill_small(lowering, in))
        return;
    address_push(lowering, in->a);
    if (is_copy) {
        address_push(lowering, in->b);
    } else { /* the byte, an i32 */
        value_push(lowering, in->b);
        if (letter_of(lowering, in->b) == 'l')
            line(lowering, "i32.wrap_i64");
    }
    value_push(lowering, in->c);
    if (letter_of(lowering, in->c) != address)
        integer_convert(lowering, address, false);
    if (lowering->features & ::wasm::FeatureBulkMemory) {
        if (is_copy)
            line(lowering, "memory.copy\t0, 0");
        else
            line(lowering, "memory.fill\t0");
        return;
    }
    Signature type;
    type.parameters.push_back(address);
    char second = 'i';
    auto function = CodegenLibraryMemset;
    const char *call = "call\tmemset";
    if (is_copy) {
        second = address;
        function = CodegenLibraryMemcpy;
        call = "call\tmemcpy";
    }
    type.parameters.push_back(second);
    type.parameters.push_back(address);
    type.result = address;
    function_declare(lowering, CODEGEN_FIXED_REFERENCE(function), type);
    line(lowering, call);
    line(lowering, "drop");
}

/* an atomic access.  Without the atomics feature a module has one thread
   and the access is a plain one, as LLVM lowers it. */
static void atomic_lower(Lowering *lowering, uint32_t value)
{
    const vir::Function *f = lowering->function;
    const vir::Insn *in = &f->insns[value];
    const bool threads = (lowering->features & ::wasm::FeatureAtomics) != 0;
    const uint32_t width = in->flags & 3;
    const vir::Insn *data = in;
    if (in->op != vir::Op::Aload)
        data = &f->insns[in->b];
    /* (a float's bits as the integer of its size) */
    const char real = type_letter(lowering, data->type);
    const bool is_float = real == 'f' || real == 'd';
    char letter = real;
    const char *to_bits = "i32.reinterpret_f32",
               *from_bits = "f32.reinterpret_i32";
    if (real == 'f') {
        letter = 'i';
    } else if (real == 'd') {
        letter = 'l';
        to_bits = "i64.reinterpret_f64";
        from_bits = "f64.reinterpret_i64";
    }
    uint32_t result = lowering->locals[value];
    auto push = [&](uint32_t operand) {
        value_push(lowering, operand);
        if (is_float)
            line(lowering, to_bits);
    };
    /* (not the bits of the value's own local) */
    const bool converted =
        is_float || (lowering->is_32 && in->type == vir::Type::Ptr);
    /* the result's bits, on the stack, to the value */
    auto finish = [&]() {
        if (converted) {
            line_unsigned(lowering, "local.get", result);
            if (is_float)
                line(lowering, from_bits);
            value_pop(lowering, value);
        }
    };
    const uint32_t full = letter_log2(letter);
    static constexpr std::array<const char *, 4> bits = {"8", "16", "32", ""};
    const char *narrow = "", *suffix = "", *atomic = "", *modify = "add";
    if (width < full) {
        narrow = bits[width];
        suffix = "_u";
    }
    if (threads)
        atomic = "atomic.";
    if (in->op == vir::Op::Axchg)
        modify = "xchg";
    const char *type = letter_name(letter);
    common::Buffer *out = lowering->out;
    const uint32_t log2 = std::min(width, full);

    if (in->op == vir::Op::Afence) {
        if (threads)
            line(lowering, "atomic.fence");
        return;
    }
    if (letter != 'i' && letter != 'l')
        fail(lowering, "an atomic access of a vector");
    if (converted && in->op != vir::Op::Astore)
        result = local_new(lowering, letter);
    address_push(lowering, in->a);
    switch (in->op) {
    case vir::Op::Aload:
        if (threads)
            common::buffer_format_append(out,
                                         "\t%s.atomic.load%s%s\t0:p2align=%u\n",
                                         type, narrow, suffix, log2);
        else
            common::buffer_format_append(out, "\t%s.load%s%s\t0:p2align=%u\n",
                                         type, narrow, suffix, log2);
        line_unsigned(lowering, "local.set", result);
        finish();
        return;
    case vir::Op::Astore:
        push(in->b);
        common::buffer_format_append(out, "\t%s.%sstore%s\t0:p2align=%u\n",
                                     type, atomic, narrow, log2);
        return;
    case vir::Op::Axchg:
    case vir::Op::Axadd:
        if (threads) {
            push(in->b);
            common::buffer_format_append(
                out, "\t%s.atomic.rmw%s.%s%s\t0:p2align=%u\n", type, narrow,
                modify, suffix, log2);
            line_unsigned(lowering, "local.set", result);
            finish();
            return;
        }
        common::buffer_format_append(out, "\t%s.load%s%s\t0:p2align=%u\n", type,
                                     narrow, suffix, log2);
        line_unsigned(lowering, "local.set", result);
        finish();
        address_push(lowering, in->a);
        push(in->b);
        if (in->op == vir::Op::Axadd) {
            line_unsigned(lowering, "local.get", result);
            typed(lowering, letter, "add");
        }
        common::buffer_format_append(out, "\t%s.store%s\t0:p2align=%u\n", type,
                                     narrow, log2);
        return;
    case vir::Op::Acas:
        /* (the expected value as the memory's: its low bytes) */
        push(in->b);
        extend(lowering, letter, 1u << width, false);
        if (threads) {
            push(in->c);
            common::buffer_format_append(
                out, "\t%s.atomic.rmw%s.cmpxchg%s\t0:p2align=%u\n", type,
                narrow, suffix, log2);
            line_unsigned(lowering, "local.set", result);
            finish();
            return;
        }
        {
            const uint32_t expected = local_new(lowering, letter);
            line_unsigned(lowering, "local.set", expected);
            common::buffer_format_append(out, "\t%s.load%s%s\t0:p2align=%u\n",
                                         type, narrow, suffix, log2);
            line_unsigned(lowering, "local.set", result);
            finish();
            address_push(lowering, in->a);
            push(in->c);
            line_unsigned(lowering, "local.get", result);
            line_unsigned(lowering, "local.get", result);
            line_unsigned(lowering, "local.get", expected);
            typed(lowering, letter, "eq");
            typed(lowering, letter, "select");
            common::buffer_format_append(out, "\t%s.store%s\t0:p2align=%u\n",
                                         type, narrow, log2);
        }
        return;
    default:
        break;
    }
}

/* the parameter of the function that `in` is (a piece of) */
static uint32_t parameter_number(Lowering *lowering, const vir::Insn *in)
{
    if (in->a == vir::GROUP_RESULT)
        return 0;
    if (in->a >= lowering->group_parameters.size() ||
        lowering->group_parameters[in->a] == UINT32_MAX)
        fail(lowering, "a parameter of an unnamed group");
    return lowering->group_parameters[in->a] + in->b;
}

VPRIV void parameter_push(Lowering *lowering, const vir::Insn *in, char want)
{
    const uint32_t parameter = parameter_number(lowering, in);
    const char have = lowering->signature.parameters[parameter];

    line_unsigned(lowering, "local.get", parameter);
    if (have == 'i' && want == 'l')
        line(lowering, "i64.extend_i32_u");
    else if (have == 'l' && want == 'i')
        line(lowering, "i32.wrap_i64");
    else if (have != want)
        fail(lowering, "a parameter of another type than its piece");
}

/* a parameter of 16 bytes, two i64, low word first: to its place */
static void parameter_lower(Lowering *lowering, uint32_t value)
{
    const vir::Insn *in = &lowering->function->insns[value];

    if (is_parameter(lowering, in))
        return;
    const uint32_t parameter = parameter_number(lowering, in);
    if (lowering->has_simd) {
        line_unsigned(lowering, "local.get", parameter);
        line(lowering, "i64x2.splat");
        line_unsigned(lowering, "local.get", parameter + 1);
        line(lowering, "i64x2.replace_lane\t1");
        value_pop(lowering, value);
        return;
    }
    for (uint32_t word = 0; word < 2; word++) {
        line_unsigned(lowering, "local.get", parameter + word);
        wide_word_pop(lowering, value, word);
    }
}

VPRIV void instruction_lower(Lowering *lowering, uint32_t value)
{
    const vir::Insn *in = &lowering->function->insns[value];

    /* (computed where it is read) */
    if (lowering->place[value] != value)
        return;
    if (is_short_pointer(lowering, value) && low_compute(lowering, in)) {
        local_set(lowering, value);
        return;
    }
    computation_lower(lowering, value);
}

/* the instruction, its result to the value's local or, of one computed
   where it is read, on the stack */
static void computation_lower(Lowering *lowering, uint32_t value)
{
    const vir::Function *f = lowering->function;
    const vir::Insn *in = &f->insns[value];
    char letter = type_letter(lowering, in->type);
    common::Buffer *out = lowering->out;

    if (simd_push(lowering, in)) {
        if (lowering->place[value] == value)
            value_pop(lowering, value);
        return;
    }
    if (in->op != vir::Op::Param && in->op != vir::Op::Call &&
        wide_instruction_lower(lowering, value))
        return;
    switch (in->op) {
    case vir::Op::Ehtypeid: /* the type's index in the function's table */
        line_unsigned(lowering, "i32.const",
                      codegen_eh_ttype_index(lowering->context,
                                             &lowering->tables,
                                             CODEGEN_REFERENCE_INDEX(in->a)));
        break;
    case vir::Op::Landingpad: /* (its values: the invoke's catch) */
    case vir::Op::Nop:
    case vir::Op::Bparam:
    case vir::Op::Barrier:
    case vir::Op::Prefetch:
        return;
    case vir::Op::Param:
        parameter_lower(lowering, value);
        return;
    case vir::Op::Add:
        binary(lowering, in, "add");
        break;
    case vir::Op::Sub:
        binary(lowering, in, "sub");
        break;
    case vir::Op::Mul:
        binary(lowering, in, "mul");
        break;
    case vir::Op::Sdiv:
        binary(lowering, in, "div_s");
        break;
    case vir::Op::Udiv:
        binary(lowering, in, "div_u");
        break;
    case vir::Op::Srem:
        binary(lowering, in, "rem_s");
        break;
    case vir::Op::Urem:
        binary(lowering, in, "rem_u");
        break;
    case vir::Op::And:
        binary(lowering, in, "and");
        break;
    case vir::Op::Or:
        binary(lowering, in, "or");
        break;
    case vir::Op::Xor:
        binary(lowering, in, "xor");
        break;
    case vir::Op::Shl:
        shift(lowering, in, "shl");
        break;
    case vir::Op::Lshr:
        shift(lowering, in, "shr_u");
        break;
    case vir::Op::Ashr:
        shift(lowering, in, "shr_s");
        break;
    case vir::Op::Rotl:
        shift(lowering, in, "rotl");
        break;
    case vir::Op::Umulhi:
        multiply_high(lowering, in, false);
        break;
    case vir::Op::Smulhi:
        multiply_high(lowering, in, true);
        break;
    case vir::Op::Neg:
        integer_constant(lowering, letter, 0);
        value_push(lowering, in->a);
        typed(lowering, letter, "sub");
        break;
    case vir::Op::Not:
        value_push(lowering, in->a);
        integer_constant(lowering, letter, -1);
        typed(lowering, letter, "xor");
        break;
    case vir::Op::Clz:
        unary(lowering, in, "clz");
        break;
    case vir::Op::Ctz:
        unary(lowering, in, "ctz");
        break;
    case vir::Op::Popcnt:
        unary(lowering, in, "popcnt");
        break;
    case vir::Op::Bswap:
        byte_swap(lowering, in);
        break;
    case vir::Op::Ext:
        extension_lower(lowering, in);
        break;
    case vir::Op::Trunc:
        low_push(lowering, in->a);
        break;
    case vir::Op::Icmp:
        integer_compare(lowering, in);
        if (letter == 'l')
            line(lowering, "i64.extend_i32_u");
        break;
    case vir::Op::Fcmp:
        float_compare(lowering, in);
        if (letter == 'l')
            line(lowering, "i64.extend_i32_u");
        break;
    case vir::Op::Select:
        value_push(lowering, in->b);
        value_push(lowering, in->c);
        condition_push(lowering, in->a);
        typed(lowering, letter, "select");
        break;
    case vir::Op::Fadd:
        binary(lowering, in, "add");
        break;
    case vir::Op::Fsub:
        binary(lowering, in, "sub");
        break;
    case vir::Op::Fmul:
        binary(lowering, in, "mul");
        break;
    case vir::Op::Fdiv:
        binary(lowering, in, "div");
        break;
    case vir::Op::Fneg:
        unary(lowering, in, "neg");
        break;
    case vir::Op::Fabs:
        unary(lowering, in, "abs");
        break;
    case vir::Op::Fsqrt:
        unary(lowering, in, "sqrt");
        break;
    case vir::Op::Fext:
        value_push(lowering, in->a);
        line(lowering, "f64.promote_f32");
        break;
    case vir::Op::Ftrunc:
        value_push(lowering, in->a);
        line(lowering, "f32.demote_f64");
        break;
    case vir::Op::S2f:
        integer_to_float(lowering, in, true);
        break;
    case vir::Op::U2f:
        integer_to_float(lowering, in, false);
        break;
    case vir::Op::F2s:
        float_to_integer(lowering, in, true);
        break;
    case vir::Op::F2u:
        float_to_integer(lowering, in, false);
        break;
    case vir::Op::Bitcast:
        bitcast_lower(lowering, in);
        break;
    case vir::Op::Ptradd:
        value_push(lowering, in->a);
        value_push(lowering, in->b);
        if (letter_of(lowering, in->b) != letter)
            integer_convert(lowering, letter, true);
        typed(lowering, letter, "add");
        break;
    case vir::Op::Psub:
        binary(lowering, in, "sub");
        if (letter_of(lowering, in->a) != letter)
            integer_convert(lowering, letter, true);
        break;
    case vir::Op::P2i:
    case vir::Op::I2p:
        value_push(lowering, in->a);
        if (letter_of(lowering, in->a) != letter)
            integer_convert(lowering, letter, false);
        break;
    case vir::Op::Load:
        load_lower(lowering, in, type_letter(lowering, in->type));
        break;
    case vir::Op::Store:
        store_lower(lowering, in);
        return;
    case vir::Op::Memcpy:
        block_operation(lowering, in, true);
        return;
    case vir::Op::Memset:
        block_operation(lowering, in, false);
        return;
    case vir::Op::Aload:
    case vir::Op::Astore:
    case vir::Op::Axchg:
    case vir::Op::Axadd:
    case vir::Op::Acas:
    case vir::Op::Afence:
        atomic_lower(lowering, value);
        return;
    case vir::Op::Call:
        call_lower(lowering, value);
        return;
    case vir::Op::VaStart:
        if (lowering->variadic_parameter == UINT32_MAX)
            fail(lowering, "va_start outside a variadic function");
        address_push(lowering, in->a);
        line_unsigned(lowering, "local.get", lowering->variadic_parameter);
        common::buffer_format_append(out, "\t%s.store\t0\n",
                                     address_type(lowering));
        return;
    case vir::Op::VaArg:
        variadic_argument_lower(lowering, value);
        return;
    case vir::Op::Tlsaddr:
        thread_local_push(lowering, in->a);
        address_widen(lowering);
        break;
    case vir::Op::Frameaddr:
        if (in->a) {
            integer_constant(lowering, 'l', 0);
        } else {
            line_unsigned(lowering, "local.get", lowering->entry_stack_local);
            address_widen(lowering);
        }
        break;
    case vir::Op::Retaddr:
        integer_constant(lowering, 'l', 0);
        break;
    case vir::Op::Alloca: {
        const char address = address_letter(lowering);

        line(lowering, "global.get\t__stack_pointer");
        value_push(lowering, in->a);
        if (letter_of(lowering, in->a) != address)
            integer_convert(lowering, address, false);
        address_constant(lowering, 15);
        typed(lowering, address, "add");
        address_constant(lowering, -16);
        typed(lowering, address, "and");
        typed(lowering, address, "sub");
        line_unsigned(lowering, "local.tee", lowering->dynamic_stack_local);
        line(lowering, "global.set\t__stack_pointer");
        line_unsigned(lowering, "local.get", lowering->dynamic_stack_local);
        address_widen(lowering);
        break;
    }
    case vir::Op::Stacksave:
        line(lowering, "global.get\t__stack_pointer");
        address_widen(lowering);
        break;
    case vir::Op::Stackrestore:
        address_push(lowering, in->a);
        if (lowering->dynamic_stack_local != UINT32_MAX)
            line_unsigned(lowering, "local.tee", lowering->dynamic_stack_local);
        line(lowering, "global.set\t__stack_pointer");
        return;
    case vir::Op::Asm:
        assembly_lower(lowering, value);
        return;
    case vir::Op::Fma: { /* no instruction: the library's */
        const char *name = "fma", *parameters = "ddd";
        if (letter == 'f') {
            name = "fmaf";
            parameters = "fff";
        }
        value_push(lowering, in->a);
        value_push(lowering, in->b);
        value_push(lowering, in->c);
        library_call(lowering, name, parameters, letter);
        break;
    }
    case vir::Op::Hext: /* compiler-rt's, a half in an i32 */
        value_push(lowering, in->a);
        if (letter == 'd')
            library_call(lowering, "__extendhfdf2", "i", letter);
        else
            library_call(lowering, "__extendhfsf2", "i", letter);
        break;
    case vir::Op::Htrunc:
        value_push(lowering, in->a);
        if (letter_of(lowering, in->a) == 'd')
            library_call(lowering, "__truncdfhf2", "d", 'i');
        else
            library_call(lowering, "__truncsfhf2", "f", 'i');
        line(lowering, "i32.const\t65535\n\ti32.and");
        if (letter == 'l')
            line(lowering, "i64.extend_i32_u");
        break;
    case vir::Op::Debugtrap:
        line(lowering, "unreachable");
        return;
    default:
        snprintf(lowering->context->vir_builder->failure_detail,
                 sizeof lowering->context->vir_builder->failure_detail,
                 "instruction %u", static_cast<unsigned>(in->op));
        fail(lowering, nullptr);
    }
    if (!letter)
        fail(lowering, "a result of no WebAssembly type");
    if (lowering->place[value] == value)
        value_pop(lowering, value);
}

} // namespace codegen::wasm
