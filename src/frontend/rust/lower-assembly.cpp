/*
 * lower-assembly.cpp: the assembly a program writes.  Every register is chosen
 * here, so that the text the back end gets has them, the constants and the
 * symbols' names in it; what it does not know is what is in which register
 * (SPEC-vir.md 8.6).
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

using codegen::gen::Scalar;

namespace
{

constexpr size_t most_operands = 64;

/* how a value is in its register */
struct Held {
    vir::Type type = vir::Type::I64;
    Scalar scalar = Scalar::I64;
    bool is_whole = false; /* a vector, all of it */
    bool is_bits = false;  /* in a register of the other kind */
    bool is_known = false; /* it may be an operand of the class */
};

void append(OwnedArray<char> &out, std::string_view text)
{
    for (const char c : text)
        out.push_back(c);
}

void append_decimal(OwnedArray<char> &out, Bits value)
{
    constexpr uint32_t base = 10;
    if (value >= base)
        append_decimal(out, value / base);
    out.push_back(static_cast<char>('0' + static_cast<uint32_t>(value % base)));
}

} // namespace

/* a `const` operand's value: a number, or a symbol and what is added to it */
void CrateLowering::assembly_constant(Expression &e, OwnedArray<char> &out)
{
    Type *t = TypeTable::known(e.type);
    if (t->is(Type::Kind::Definition)) {
        append_name(function_symbol(t), out);
        return;
    }
    if (t->is(Type::Kind::Closure) && !t->is_coroutine() &&
        !program.layout_of(t).size) {
        append_name(pointed_closure_symbol(t), out);
        return;
    }
    const uint64_t size = program.layout_of(t).size;
    constexpr uint64_t word = 8;
    if (!t->is(Type::Kind::Integer) &&
        (!program.is_thin_pointer(*t) || size != word)) {
        program.unit.error(e.at, nullptr,
                           "invalid type for `const` operand: `%s` is no "
                           "integer or thin pointer",
                           Spelled(program.types, e.type).c_str());
        return;
    }
    cc::RawData data{};
    uint64_t at = 0;
    if (!known_data(e, data, at))
        return;
    for (uint32_t i = 0; i < data.relocation_count; i++) {
        const cc::RawRelocation &r = data.relocations[i];
        if (r.offset != at)
            continue;
        append_name(r.reference, out);
        if (r.addend) {
            Bits distance = static_cast<uint64_t>(r.addend);
            char sign = '+';
            if (r.addend < 0) {
                sign = '-';
                distance = uint64_t{0} - static_cast<uint64_t>(r.addend);
            }
            out.push_back(sign);
            append_decimal(out, distance);
        }
        return;
    }
    constexpr uint32_t byte = 8;
    Bits value = 0;
    for (uint64_t i = size; i-- > 0;)
        value = value << byte | data.bytes[at + i];
    const uint64_t width = size * byte;
    const bool is_negative = codegen::gen::scalar_is_signed(scalar_of(*t)) &&
                             (value >> (width - 1) & 1) != 0;
    if (is_negative) {
        out.push_back('-');
        value = Bits{0} - value;
        if (width < sizeof(Bits) * byte)
            value &= (Bits{1} << width) - 1;
    }
    append_decimal(out, value);
}

/* a symbol as assembly text names it: Mach-O's have a '_' before what the
   language says */
static void append_symbol(OwnedArray<char> &out, const Unit &unit,
                          std::string_view name)
{
    if (unit.target == pp::PpDarwin)
        out.push_back('_');
    append(out, name);
}

/* symbol, which nothing but the text may refer to */
void CrateLowering::append_name(Symbol symbol, OwnedArray<char> &out)
{
    object.place(symbol, {}, false, true);
    append_symbol(out, program.unit, object.name(symbol));
}

void CrateLowering::assembly_symbol(const Expression &e, OwnedArray<char> &out)
{
    Symbol symbol = 0;
    Type *t = TypeTable::known(e.left->type);
    if (t->is(Type::Kind::Definition))
        symbol = function_symbol(t);
    else if (e.left->constant)
        symbol = static_symbol(*e.left->constant);
    if (symbol)
        append_name(symbol, out);
}

/* the text, `registers` those of its operands; first_label: the operands'
   count, which the labels are numbered from */
void CrateLowering::assembly_text(const Assembly &of, const Expression &given,
                                  const uint32_t *registers,
                                  uint32_t first_label, OwnedArray<char> &out)
{
    const bool is_arm = program.unit.architecture() == "aarch64";
    const bool is_intel = !is_arm && !(of.options & assembly_option::AttSyntax);
    if (is_intel)
        append(out, ".intel_syntax noprefix\n");
    for (const AssemblyPiece &piece : of.pieces) {
        for (const uint8_t c : piece.text) {
            /* (the back end reads it as C's extended asm on arm64, and
               everywhere if there are labels) */
            const bool is_read = registers && (is_arm || of.labels);
            if ((c == '%' && is_read) ||
                (of.labels && !is_arm && (c == '{' || c == '|' || c == '}')))
                out.push_back('%');
            out.push_back(static_cast<char>(c));
        }
        if (piece.operand == AssemblyOperand::none)
            continue;
        const AssemblyOperand &o = of.operands[piece.operand];
        if (o.kind == AssemblyOperand::Kind::Constant) {
            if (!is_arm && !is_intel)
                out.push_back('$');
            assembly_constant(*given.items[o.input], out);
        } else if (o.kind == AssemblyOperand::Kind::Symbol) {
            assembly_symbol(*given.items[o.input], out);
        } else if (o.kind == AssemblyOperand::Kind::Label) {
            append(out, "%l");
            append_decimal(out, first_label + o.output - 1);
        } else if (registers) {
            if (!is_arm && !is_intel)
                out.push_back('%');
            if (!is_arm && !is_intel && of.labels)
                out.push_back('%');
            write_register(out, o.where, registers[piece.operand],
                           piece.modifier, is_arm);
        }
    }
    if (is_intel)
        append(out, "\n.att_syntax prefix");
}

/* the naked_asm! or global_asm! that is all of f's body, or null */
static const Expression *only_assembly(const Function &f)
{
    const Expression *e = f.body->tail;
    if (!e && f.body->statements.count)
        e = f.body->statements[0].value;
    while (e && e->kind == Expression::Kind::Block && e->is_unsafe)
        e = e->block->tail;
    if (f.body->statements.count > 1 ||
        (f.body->tail && f.body->statements.count) || !e ||
        !e->more().assembly ||
        e->more().assembly->kind == Assembly::Kind::Inline)
        return nullptr;
    return e;
}

/* a function that is no more than its text */
void CrateLowering::write_assembly(const Type &definition)
{
    const Function &f = *definition.function;
    const Expression *e = only_assembly(f);
    if (!e) {
        program.unit.error(f.at, "E0787",
                           "naked functions must contain a single "
                           "`naked_asm!` invocation");
        return;
    }
    OwnedArray<char> out;
    std::string_view section;
    if (f.placement.section)
        section = {
            program.unit.text_of(f.placement.section),
            static_cast<size_t>(program.unit.length_of(f.placement.section))};
    if (f.is_naked) {
        const std::string_view name = object.name(definition.symbol);
        if (section.empty()) {
            append(out, ".text");
        } else {
            append(out, ".section ");
            append(out, section);
            append(out, ",\"ax\",@progbits");
        }
        append(out, "\n.balign ");
        constexpr uint32_t least = 16;
        append_decimal(out, std::max(f.placement.align, least));
        if (f.placement.is_weak || is_exported(program, definition)) {
            append(out, "\n.globl ");
            if (f.placement.is_weak)
                append(out, "\n.weak ");
            append_symbol(out, program.unit, name);
        }
        append(out, "\n.type ");
        append_symbol(out, program.unit, name);
        append(out, ",@function\n");
        append_symbol(out, program.unit, name);
        append(out, ":\n");
        assembly_text(*e->more().assembly, *e->items[0], nullptr, 0, out);
        append(out, "\n.size ");
        append_symbol(out, program.unit, name);
        append(out, ",.-");
        append_symbol(out, program.unit, name);
        out.push_back('\n');
        append(out, ".text\n");
    } else {
        assembly_text(*e->more().assembly, *e->items[0], nullptr, 0, out);
    }
    object.file_assembly({out.data(), out.size()});
}

/* asm!, one that is run where it is written */
class AssemblyLowering
{
  public:
    AssemblyLowering(FunctionLowering &of, const Expression &e)
        : lowering(of), call(e), assembly(*e.more().assembly),
          given(*e.items[0]), b(of.b),
          is_arm(of.unit.architecture() == "aarch64"),
          target(of.crate.object.target())
    {
    }
    Value run(Value into);

  private:
    using Kind = AssemblyOperand::Kind;
    /* the operand's descriptor (SPEC-vir.md 8.6) */
    static constexpr uint32_t in_register = 0, in_vector = 4U << 16,
                              in_slot = 5U << 16, is_vector_number = 1U << 6,
                              in_out = 1U << 24;

    static bool is_in_register(const AssemblyOperand &o)
    {
        return o.kind == Kind::In || o.kind == Kind::Out ||
               o.kind == Kind::InOut;
    }
    struct Registers {
        uint32_t in = 0, out = 0; /* that inputs, outputs are in */
        /* those written before all inputs are read */
        uint32_t early = 0;
        uint32_t clobbered = 0;
    };

    Type *input_type(const AssemblyOperand &o) const;
    Type *output_type(const AssemblyOperand &o) const;
    Held held(Type *t, const AssemblyOperand &o) const;
    void refuse(const AssemblyOperand &o, Type *t);
    bool choose();
    bool choose_one(uint32_t i, bool is_explicit, bool is_input);
    Value read(const AssemblyOperand &o, const Held &as);
    void write(Value at, const Held &as, Value v);
    void describe(uint32_t operand, uint32_t i, uint32_t more);
    uint32_t describe_inputs(uint32_t results);
    void describe_clobbers();
    uint32_t record(uint32_t results, uint32_t reads);
    Value place_of(Value into, uint32_t output) const;
    bool has_room(uint32_t reads);
    void too_many();
    static Scalar scalar_of_type(vir::Type type);
    Value statement(Value into);
    Value branch(Value into);
    Registers &file_of(const AssemblyOperand &o)
    {
        if (o.where.file == RegisterFile::Vector)
            return vectors;
        return generals;
    }

    FunctionLowering &lowering;
    const Expression &call;
    const Assembly &assembly;
    const Expression &given; /* the tuple of the inputs */
    FunctionBuilder &b;
    const bool is_arm;
    const vir::Target target;
    Registers generals, vectors;
    /* where each operand's value is, and what the template calls that */
    std::array<uint32_t, most_operands> places{}, printed{}, bits{};
    std::array<Held, most_operands> inputs{}, outputs{};
    std::array<Value, most_operands> values{};
    OwnedArray<uint32_t> words;
};

Type *AssemblyLowering::input_type(const AssemblyOperand &o) const
{
    return TypeTable::known(used_type(given.items[o.input]));
}

Type *AssemblyLowering::output_type(const AssemblyOperand &o) const
{
    return TypeTable::known(call.type)->arguments[o.output];
}

void AssemblyLowering::refuse(const AssemblyOperand &o, Type *t)
{
    lowering.unit.error(o.at, nullptr,
                        "cannot use value of type `%s` for inline assembly in "
                        "this register",
                        Spelled(lowering.types, t).c_str());
}

Held AssemblyLowering::held(Type *t, const AssemblyOperand &o) const
{
    constexpr uint64_t vector = 16, wide = 32, word = 8, half = 4;
    const bool in_vectors = o.where.file == RegisterFile::Vector;
    const uint64_t size = lowering.program.layout_of(t).size;
    const Form form = lowering.crate.form_of(t);
    if (t->is(Type::Kind::Definition))
        return {.scalar = Scalar::Ptr,
                .is_known = !in_vectors && o.where.most == word};
    if (size < o.where.least || size > o.where.most ||
        t->is(Type::Kind::Bool) || t->is(Type::Kind::Character) ||
        t->is(Type::Kind::Tuple) || t->is(Type::Kind::Array) ||
        t->is(Type::Kind::Closure))
        return {};
    if (size >= vector) {
        Held made{.type = vir::Type::I64x2, .is_whole = true, .is_known = true};
        if (size == wide)
            made.type = vir::Type::I64x4;
        if (t->is(Type::Kind::Reference) || t->is(Type::Kind::Pointer))
            made.is_known = false;
        return made;
    }
    Held made{.is_known = true};
    if (form == Form::Scalar) {
        made.scalar = scalar_of(*t);
    } else if (size == word) {
        made.scalar = Scalar::U64;
    } else if (size == half) {
        made.scalar = Scalar::U32;
    } else if (size == 2) {
        made.scalar = Scalar::U16;
    } else if (size == 1) {
        made.scalar = Scalar::U8;
    } else {
        return {};
    }
    made.is_bits = codegen::gen::scalar_is_float(made.scalar) != in_vectors;
    made.type = codegen::gen::scalar_type(made.scalar);
    if (in_vectors) {
        made.type = vir::Type::F32;
        if (size == word)
            made.type = vir::Type::F64;
    } else if (made.is_bits) {
        made.type = vir::Type::I32;
        if (size == word)
            made.type = vir::Type::I64;
    }
    return made;
}

/* a register for operand i; false: there are too many */
bool AssemblyLowering::choose_one(uint32_t i, bool is_explicit, bool is_input)
{
    const AssemblyOperand &o = assembly.operands[i];
    if (!is_in_register(o) || o.where.file == RegisterFile::Other ||
        o.where.is_explicit != is_explicit || (o.kind == Kind::In) != is_input)
        return true;
    Registers &file = file_of(o);
    /* (a register that only the end of the text writes may have an input) */
    uint32_t avoided = file.in | file.out | file.early | file.clobbered;
    if (is_input && !(o.where.allowed & ~avoided))
        avoided = file.in | file.early;
    if (is_explicit)
        avoided = 0;
    uint32_t number = 0;
    while (number < 32 && !((o.where.allowed & ~avoided) >> number & 1))
        number++;
    if (number == 32)
        return false;
    const uint32_t mask = 1U << number;
    places[i] = printed[i] = number;
    if (o.input != AssemblyOperand::none)
        file.in |= mask;
    if (!is_input) {
        if (!o.is_late || o.kind == Kind::InOut)
            file.early |= mask;
        file.out |= mask;
        file.clobbered |= mask;
    }
    return true;
}

bool AssemblyLowering::choose()
{
    generals.clobbered = assembly.general;
    vectors.clobbered = assembly.vector;
    if (!is_arm)
        vectors.clobbered &= UINT16_MAX;
    const uint32_t count = assembly.operands.count;
    for (const bool is_explicit : {true, false})
        for (const bool is_input : {false, true})
            for (uint32_t i = 0; i < count; i++)
                if (!choose_one(i, is_explicit, is_input))
                    return false;
    /* one the back end needs itself: the value is moved there from another */
    for (uint32_t i = 0; i < count; i++) {
        const AssemblyOperand &o = assembly.operands[i];
        const bool is_vector = o.where.file == RegisterFile::Vector;
        if (!is_in_register(o) || !o.where.is_explicit ||
            o.where.file == RegisterFile::Other ||
            (o.input == AssemblyOperand::none &&
             o.output == AssemblyOperand::none))
            continue;
        if (is_vector)
            bits[i] =
                codegen::gen::asm_vector_stand_in_bits(target, printed[i]);
        else
            bits[i] = codegen::gen::asm_stand_in_bits(target, printed[i]);
        if (!bits[i])
            continue;
        std::string_view name = "reg";
        if (is_vector && is_arm)
            name = "vreg";
        else if (is_vector)
            name = "xmm_reg";
        Registers &file = file_of(o);
        file.clobbered |= 1U << printed[i];
        const uint32_t free = register_class(name, is_arm)->allowed &
                              ~(file.in | file.out | file.clobbered);
        uint32_t number = 0;
        while (number < 32 && !(free >> number & 1))
            number++;
        if (number == 32)
            return false;
        places[i] = number;
        file.in |= 1U << number;
        if (o.output != AssemblyOperand::none)
            file.clobbered |= 1U << number;
    }
    return true;
}

Value AssemblyLowering::read(const AssemblyOperand &o, const Held &as)
{
    Expression *item = given.items[o.input];
    Type *t = input_type(o);
    Value v = lowering.evaluate(item);
    if (t->is(Type::Kind::Definition))
        return b.symbol_address(lowering.crate.function_symbol(t));
    const uint32_t align = lowering.program.layout_of(t).align;
    if (as.is_whole)
        return b.load_vector(v, as.type, align);
    if (lowering.crate.form_of(t) == Form::Memory)
        v = b.load({.address = v, .scalar = as.scalar, .align = align});
    if (!as.is_bits)
        return v;
    if (as.scalar == Scalar::Ptr)
        v = b.convert(v, Scalar::Ptr, Scalar::U64);
    return b.bitcast(v, as.type);
}

void AssemblyLowering::write(Value at, const Held &as, Value v)
{
    if (as.is_whole) {
        b.store_vector(at, v, 1);
        return;
    }
    if (as.is_bits) {
        v = b.bitcast(v, codegen::gen::scalar_type(as.scalar));
    }
    b.store({.address = at, .scalar = as.scalar, .align = 1}, v);
}

void AssemblyLowering::describe(uint32_t operand, uint32_t i, uint32_t more)
{
    constexpr uint32_t register_shift = 8;
    uint32_t number = places[i], kind = in_register;
    if (assembly.operands[i].where.file == RegisterFile::Vector) {
        number |= is_vector_number;
        kind = in_vector;
    }
    words.push_back(operand | number << register_shift | kind | bits[i] | more);
}

void AssemblyLowering::too_many()
{
    lowering.unit.error(assembly.at, nullptr,
                        "inline assembly requires more registers than "
                        "available");
}

Scalar AssemblyLowering::scalar_of_type(vir::Type type)
{
    switch (type) {
    case vir::Type::Ptr:
        return Scalar::Ptr;
    case vir::Type::F32:
        return Scalar::F32;
    case vir::Type::F64:
        return Scalar::F64;
    case vir::Type::I32:
        return Scalar::U32;
    default:
        return Scalar::U64;
    }
}

Value AssemblyLowering::run(Value into)
{
    if (assembly.kind == Assembly::Kind::Naked)
        lowering.unit.error(assembly.at, nullptr,
                            "the `naked_asm!` macro can only be used in "
                            "functions marked with `#[unsafe(naked)]`");
    constexpr uint32_t none = AssemblyOperand::none;
    const uint32_t count = assembly.operands.count;
    /* (the text is not reached) */
    for (const AssemblyOperand &o : assembly.operands)
        if (is_in_register(o) && o.input != none &&
            input_type(o)->is(Type::Kind::Never)) {
            for (Expression *item : given.items)
                lowering.evaluate(item);
            return lowering.anything(call.type, into);
        }
    if (assembly.options & assembly_option::MayUnwind && lowering.unwinds)
        lowering.unit.unsupported(assembly.at, "`asm!` that may unwind");
    if (count > most_operands || !choose()) {
        too_many();
        return lowering.anything(call.type, into);
    }
    for (uint32_t i = 0; i < count; i++) {
        const AssemblyOperand &o = assembly.operands[i];
        if (!is_in_register(o))
            continue;
        if (o.input != none)
            inputs[i] = held(input_type(o), o);
        if (o.output != none)
            outputs[i] = held(output_type(o), o);
        if (o.input != none && !inputs[i].is_known)
            refuse(o, input_type(o));
        else if (o.output != none && !outputs[i].is_known)
            refuse(o, output_type(o));
        else
            continue;
        return lowering.anything(call.type, into);
    }
    for (uint32_t i = 0; i < count; i++)
        if (assembly.operands[i].input != none && inputs[i].is_known)
            values[i] = read(assembly.operands[i], inputs[i]);

    if (assembly.labels)
        return branch(into);
    return statement(into);
}

/* the number of the back end's for the text; first_label: the operands' count */
uint32_t AssemblyLowering::record(uint32_t results, uint32_t reads)
{
    OwnedArray<char> text;
    lowering.crate.assembly_text(assembly, given, printed.data(),
                                 results + reads, text);
    return lowering.crate.object.assembly(
        {text.data(), text.size()}, results, reads, assembly.labels,
        !(assembly.options & assembly_option::Pure));
}

/* the values that are read, behind the results; how many */
uint32_t AssemblyLowering::describe_inputs(uint32_t results)
{
    uint32_t reads = 0;
    for (uint32_t i = 0; i < assembly.operands.count; i++) {
        if (!inputs[i].is_known)
            continue;
        describe(results + reads, i, 0);
        words.push_back(values[i].id);
        reads++;
    }
    return reads;
}

void AssemblyLowering::describe_clobbers()
{
    /* (x19 to x28 in an operand: the prologue saves them) */
    constexpr uint32_t arm_saved = 0x1ff80000U;
    if (is_arm)
        generals.clobbered |= generals.in & arm_saved;
    words.push_back(generals.clobbered);
    words.push_back(vectors.clobbered);
}

/* where output i is in the tuple of them */
Value AssemblyLowering::place_of(Value into, uint32_t output) const
{
    const Layout &layout = lowering.program.layout_of(call.type);
    return b.offset(into,
                    static_cast<int64_t>(layout.variants[0][output].offset));
}

bool AssemblyLowering::has_room(uint32_t reads)
{
    if (reads <= vir::REGISTER_CONSTRAINT_MAX)
        return true;
    lowering.unit.unsupported(assembly.at, "this many operands of `asm!`");
    return false;
}

Value AssemblyLowering::statement(Value into)
{
    const uint32_t count = assembly.operands.count;
    words.push_back(0);
    words.push_back(0);
    vir::Type type = vir::Type::Void;
    uint32_t results = 0;
    for (uint32_t i = 0; i < count; i++)
        if (outputs[i].is_known) {
            describe(results++, i, 0);
            type = outputs[i].type;
        }
    const uint32_t reads = describe_inputs(results);
    if (!has_room(reads))
        return lowering.anything(call.type, into);
    words[0] = results;
    words[1] = reads;
    describe_clobbers();
    if (results > 1)
        type = vir::Type::Multi;
    const Value made = b.inline_assembly(record(results, reads), words.data(),
                                         words.size(), type);
    if (TypeTable::known(call.type)->is(Type::Kind::Never)) {
        b.trap();
        return {};
    }
    if (!results)
        return {};
    std::array<Value, most_operands> had{};
    uint32_t number = 0;
    for (uint32_t i = 0; i < count; i++)
        if (outputs[i].is_known) {
            had[i] = made;
            if (results > 1)
                had[i] = b.asm_result(made, outputs[i].type, number);
            number++;
        }
    if (!into.id)
        into = lowering.slot_of(call.type);
    for (uint32_t i = 0; i < count; i++)
        if (outputs[i].is_known)
            write(place_of(into, assembly.operands[i].output), outputs[i],
                  had[i]);
    return into;
}

/* one with labels: each result is written by the back end to a slot, on every
   way out, for which it needs the slot's address in a register */
Value AssemblyLowering::branch(Value into)
{
    const uint32_t count = assembly.operands.count;
    constexpr uint32_t slot_size = 16;
    if (!into.id)
        into = lowering.slot_of(call.type);
    words.push_back(0);
    words.push_back(0);
    std::array<Value, most_operands> slots{};
    uint32_t results = 0, slot_words = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (!outputs[i].is_known)
            continue;
        if (outputs[i].type == vir::Type::I64x4) {
            lowering.unit.unsupported(assembly.at,
                                      "a result of 32 bytes beside a label");
            return into;
        }
        const uint32_t free =
            register_class("reg", is_arm)->allowed &
            ~(generals.in | generals.out | generals.early | generals.clobbered);
        uint32_t number = 0;
        while (number < 32 && !(free >> number & 1))
            number++;
        if (number == 32) {
            too_many();
            return into;
        }
        generals.in |= 1U << number;
        slots[i] = b.slot(slot_size, slot_size);
        /* what is in the register before: an input, or anything */
        Value before{};
        for (uint32_t k = 0; k < count; k++)
            if (inputs[k].is_known && places[k] == places[i] &&
                assembly.operands[k].where.file ==
                    assembly.operands[i].where.file)
                before = values[k];
        if (!before.id && outputs[i].is_whole)
            before = b.load_vector(slots[i], outputs[i].type, slot_size);
        else if (!before.id)
            before = b.load({.address = slots[i],
                             .scalar = scalar_of_type(outputs[i].type),
                             .align = slot_size});
        describe(results, i, in_out);
        words.push_back(before.id);
        constexpr uint32_t register_shift = 8;
        words.push_back(results | number << register_shift | in_slot);
        words.push_back(slots[i].id);
        results++;
        slot_words += 2;
    }
    const uint32_t reads = describe_inputs(results);
    if (!has_room(reads + slot_words))
        return into;
    words[1] = reads + slot_words;
    describe_clobbers();
    OwnedArray<codegen::gen::Label> targets;
    for (uint32_t i = 0; i <= assembly.labels; i++)
        targets.push_back(b.label());
    b.inline_assembly_goto(record(results, reads), words.data(), words.size(),
                           targets.data(), targets.size());
    const codegen::gen::Label end = b.label();
    const Type *all = TypeTable::known(call.type);
    const Scalar number = scalar_of(*all->arguments[all->arguments.count - 1]);
    for (uint32_t i = 0; i <= assembly.labels; i++) {
        b.place_alone(targets[i]);
        for (uint32_t k = 0; k < count; k++) {
            if (!outputs[k].is_known)
                continue;
            Value v{};
            if (outputs[k].is_whole)
                v = b.load_vector(slots[k], outputs[k].type, slot_size);
            else
                v = b.load({.address = slots[k],
                            .scalar = scalar_of_type(outputs[k].type),
                            .align = slot_size});
            write(place_of(into, assembly.operands[k].output), outputs[k], v);
        }
        b.store({.address = place_of(into, all->arguments.count - 1),
                 .scalar = number,
                 .align = 1},
                b.integer(codegen::gen::scalar_type(number), i));
        b.branch(end);
    }
    b.place(end);
    return into;
}

Value FunctionLowering::evaluate_assembly(const Expression &e, Value into)
{
    return AssemblyLowering(*this, e).run(into);
}

} // namespace rust

} // extern "C++"
