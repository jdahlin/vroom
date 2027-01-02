/*
 * assembly-code.cpp: inline assembly for every front end (include/codegen/assembly-code.h; SPEC-vir.md 8.6, 15.10; the
 * descriptors' bits in builder.cppm).
 */
module;

#include <algorithm>
#include <array>
#include <bit>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include "frontend/assembly-constraint.h"

module codegen;

import :internal;
import :builder;
import :x64;

extern "C++" {

namespace codegen::gen
{

using Type = AssemblyOperand::Type;

static bool one_of(const char *letters, char letter)
{
    return letter && strchr(letters, letter);
}

static std::optional<Scalar> integer_of_size(uint64_t size)
{
    switch (size) {
    case 1:
        return Scalar::U8;
    case 2:
        return Scalar::U16;
    case 4:
        return Scalar::U32;
    case 8:
        return Scalar::U64;
    default:
        return std::nullopt;
    }
}

static bool is_float(const AssemblyOperand &o)
{
    return o.type == Type::Scalar && scalar_is_float(o.scalar);
}

static bool is_scalable(const AssemblyOperand &o)
{
    return o.type == Type::ScalableVector || o.type == Type::ScalablePredicate;
}

static bool is_wide_integer(const AssemblyOperand &o)
{
    return o.type == Type::Wide && o.size == 16 && o.wide != WideKind::X87 &&
           o.wide != WideKind::Binary128;
}

void AssemblyCode::Classes::letter(char c)
{
    immediate = true;
    const size_t length = strlen(letters.data());
    if (length + 1 < letters.size())
        letters[length] = c;
}

AssemblyCode::AssemblyCode(FunctionBuilder &builder, cc::Unit *its_unit,
                           vir::Target its_target, bool has_vector_registers)
    : b(builder), unit(its_unit), target(its_target),
      x64(its_target == vir::Target::X8664linux),
      has_vectors(has_vector_registers)
{
}

bool AssemblyCode::is_arm64() const
{
    return !x64 && !vir::target_is_wasm(target);
}

/* ---------------- constraints ---------------- */

std::optional<uint32_t> AssemblyCode::output_named(std::string_view name) const
{
    for (uint32_t i = 0; i < statement.operands.size(); i++)
        if (statement.operands[i].is_output &&
            !statement.operands[i].name.empty() &&
            statement.operands[i].name == name)
            return i;
    return std::nullopt;
}

/* [impl.clang] "X", any operand: the place clang gives a value of its type */
void AssemblyCode::any_class(const AssemblyOperand &o, Classes &out) const
{
    if (is_float(o) || o.type == Type::Vector ||
        (o.type == Type::Wide && !is_wide_integer(o))) {
        if (!x64 || is_float(o) || (o.type == Type::Vector && o.size == 16))
            out.in_vector = true;
        else
            out.in_memory = true;
    } else if (o.type != Type::Scalar) {
        out.in_memory = true;
    } else {
        out.in_register = true;
        if (!o.is_output && (o.scalar != Scalar::Ptr || o.names_function))
            out.letter('i');
    }
}

/* the letters of alternative number `alternative` of o's constraint */
const char *AssemblyCode::classes_of(const AssemblyOperand &o,
                                     uint32_t alternative, Classes &out) const
{
    static constexpr const char *what = "an asm constraint of this form";
    const char *registers = "rpg", *memory = "mQogV<>", *vectors = "wxy";
    const char *immediates = "iInJKLMNsgS";
    if (x64) {
        registers = "rqRQgpl";
        memory = "mogV<>";
        vectors = "xvy";
        immediates = "inIJKLMNOeZsg";
    }
    static constexpr const char *register_letters = "abcdSD";
    static constexpr std::array<uint8_t, 6> register_numbers = {Rax, Rbx, Rcx,
                                                                Rdx, Rsi, Rdi};
    const char *c = o.constraint;
    for (; alternative; alternative--) {
        c += strcspn(c, ",");
        if (!*c)
            return what;
        c++;
    }
    for (; *c && *c != ','; c++) {
        if (*c == '&') {
            out.early = true;
        } else if (one_of("=+%?!*EF", *c)) {
            /* (commutative, hints for the choice between alternatives, and constants of floating-point types) */
        } else if (*c == '#') {
            c += strcspn(c, ",") - 1;
        } else if (*c >= '0' && *c <= '9' && !o.is_output) {
            out.tied =
                out.tied.value_or(0) * 10 + static_cast<uint32_t>(*c - '0');
        } else if (!o.is_output && *c == '[') {
            const size_t length = strcspn(c + 1, "]");
            out.tied = output_named({c + 1, length});
            if (!out.tied)
                return "a matching asm constraint of this form";
            c += length;
            if (*c)
                c++;
        } else if (o.is_output && !strncmp(c, "@cc", 3)) {
            /* the condition into a register (the back end's setcc, cset) */
            out.in_register = true;
            c += strcspn(c, ",") - 1;
        } else if (*c == 'X') {
            any_class(o, out);
        } else if (x64 && one_of(register_letters, *c)) {
            out.fixed = register_numbers[static_cast<size_t>(
                strchr(register_letters, *c) - register_letters)];
            out.in_register = true;
        } else if (x64 && *c == 'A') {
            /* [impl.clang]: rdx:rax for a value of two registers, of one rax alone */
            out.fixed = Rax;
            out.in_register = true;
            out.pair = o.size > 8;
        } else if (x64 && *c == 't') {
            out.top = true;
        } else if (x64 && *c == 'u') {
            out.below_top = true;
        } else if (x64 && *c == 'f') {
            out.any_x87 = true;
        } else if (x64 && *c == 'W' && c[1] == 's') {
            /* a symbol's address (+ offset), printed without a '$' */
            out.letter('s');
            c++;
        } else if (x64 && *c == 'Y' && one_of("zit2m", c[1])) {
            out.in_vector = true;
            if (c[1] == 'z')
                out.fixed_vector = 0;
            out.mmx = c[1] == 'm';
            c++;
        } else if (is_arm64() && *c == 'U' && c[1] == 'm' && c[2]) {
            out.in_memory = true;
            c += 2;
        } else if (is_arm64() && *c == 'U' && c[1] == 'p' && c[2]) {
            if (!is_scalable(o))
                return "a predicate register asm operand";
            out.predicate = true;
            c += 2;
        } else if (is_arm64() && *c == 'U' && c[1] == 'c' && c[2]) {
            /* one of w8-w11 or of w12-w15 */
            out.in_register = true;
            out.first = 8;
            if (c[2] == 'j')
                out.first = 12;
            c += 2;
        } else if (!x64 && *c == 'Z') {
            out.immediate = true;
            out.zero = true;
        } else if (one_of(registers, *c) || one_of(memory, *c) ||
                   one_of(vectors, *c) || one_of(immediates, *c)) {
            out.in_register |= one_of(registers, *c);
            out.in_memory |= one_of(memory, *c);
            if (one_of(immediates, *c))
                out.letter(*c);
            if (one_of(vectors, *c)) {
                out.in_vector = true;
                out.low = is_arm64() && *c != 'w';
                out.mmx |= x64 && *c == 'y';
            }
        } else {
            return what;
        }
    }
    /* (WebAssembly's "r" is a local of the operand's own type) */
    if (vir::target_is_wasm(target) && out.in_register && is_float(o)) {
        out.in_register = false;
        out.in_vector = true;
    }
    return nullptr;
}

bool assembly_needs_constant(vir::Target target, const char *constraint)
{
    const char *places = "rpgmQoVwxyUX0123456789[";
    const char *constants = "iInJKLMNsS";
    if (target == vir::Target::X8664linux) {
        places = "rqRQglpmoVxvyabcdSDAtufXY0123456789[";
        constants = "inIJKLMNOeZs";
    }
    return !strpbrk(constraint, places) && strpbrk(constraint, constants);
}

/* a value of o's type has a general register */
bool AssemblyCode::fits_register(const AssemblyOperand &o) const
{
    return o.type == Type::Scalar ||
           (!is_scalable(o) && integer_of_size(o.size));
}

bool AssemblyCode::fits_immediate(const AssemblyOperand &o, const Classes &c,
                                  int64_t &printed) const
{
    if (!o.constant || !c.immediate || is_float(o))
        return false;
    uint64_t bits = 8 * o.size;
    if (o.type == Type::Scalar)
        bits = asm_constant_bits(o.scalar);
    /* (what else would do tells how a bool is printed) */
    std::array<char, 26> letters{};
    memcpy(letters.data(), c.letters.data(), c.letters.size());
    if (c.in_register || c.in_memory)
        letters[strlen(letters.data())] = 'r';
    return asm_immediate(target, letters.data(), *o.constant, bits, printed);
}

/* whether the operand can be where the letters of an alternative say */
bool AssemblyCode::takes(const AssemblyOperand &o, const Classes &c) const
{
    if (c.tied || c.in_vector || c.top || c.below_top || c.any_x87 ||
        c.predicate || c.pair)
        return true;
    if (c.in_register)
        return fits_register(o) || is_wide_integer(o) || c.in_memory;
    if (c.in_memory)
        return o.is_output || o.has_address || o.type != Type::Scalar;
    int64_t printed = 0;
    return fits_immediate(o, c, printed) ||
           (c.zero && o.constant && !*o.constant) ||
           (o.type == Type::Scalar && o.scalar == Scalar::Ptr &&
            o.names_function);
}

/* the alternatives are chosen together: the same one of every operand, the first that all of them can have */
const char *AssemblyCode::choose_alternative()
{
    uint32_t count = 1;
    for (const Operand &o : operands) {
        uint32_t commas = 1;
        for (const char *c = o.of.constraint; *c; c++)
            commas += *c == ',';
        count = std::max(count, commas);
    }
    const char *why = nullptr;
    for (uint32_t alternative = 0; alternative < count; alternative++) {
        why = nullptr;
        uint32_t inputs = general.clobbered, outputs = general.clobbered;
        for (Operand &o : operands) {
            o.classes = {};
            why = classes_of(o.of, alternative, o.classes);
            if (!why && count > 1) {
                bool fits = takes(o.of, o.classes);
                if (const auto fixed = o.classes.fixed) {
                    const uint32_t bit = 1U << *fixed;
                    const bool is_read =
                        !o.of.is_output || o.in_out || o.classes.early;
                    fits &= !(is_read && (inputs & bit)) &&
                            !(o.of.is_output && (outputs & bit));
                    if (is_read)
                        inputs |= bit;
                    if (o.of.is_output)
                        outputs |= bit;
                }
                if (!fits)
                    why = "asm operands that no constraint alternative takes";
            }
            if (why)
                break;
        }
        if (!why)
            return nullptr;
    }
    return why;
}

/* [ext:gnu_asm_labels] (GCC manual 6.48.5.2): an operand that is a local register variable is in its register,
   whichever file of registers its constraint asks for ([impl.clang]) */
const char *AssemblyCode::bind_variable(Operand &o) const
{
    Classes &c = o.classes;
    if (!o.of.register_name || (!c.in_register && !c.in_vector))
        return nullptr;
    const auto number = asm_vector_register(target, o.of.register_name);
    const auto integer = asm_general_register(target, o.of.register_name);
    if (!number && !integer)
        return "a register variable not in a general register";
    c.fixed = integer;
    c.fixed_vector = number;
    c.in_register = integer.has_value();
    c.in_vector = number.has_value();
    c.in_memory = c.immediate = c.low = false;
    return nullptr;
}

/* an operand in a vector register: false, the type has none */
bool AssemblyCode::constrain_vector(Operand &o) const
{
    const AssemblyOperand &of = o.of;
    o.is_whole = false;
    vir::Type type = vir::Type::Void;
    if (of.type == Type::Scalar) {
        o.scalar = of.scalar;
    } else if (of.size == 16 && of.type != Type::Scalar) {
        /* (without SSE2 there is no vector register; x86-64 has __int128 and __float128 in one too, as clang and GCC) */
        if (x64 && ((of.type != Type::Vector && of.type != Type::Wide) ||
                    (of.type == Type::Wide && of.wide == WideKind::X87) ||
                    !has_vectors))
            return false;
        type = vir::Type::I64x2;
        if (of.type == Type::Vector && of.scalar == Scalar::F32)
            type = vir::Type::F32x4;
        else if (of.type == Type::Vector && of.scalar == Scalar::F64)
            type = vir::Type::F64x2;
        else if (of.type == Type::Vector && scalar_size(of.scalar) == 4)
            type = vir::Type::I32x4;
    } else if (of.type == Type::Vector) {
        /* (the 64 bits of an arm64 d register, or of x86-64's MMX type, which is in an xmm register) */
        if (of.size != 8 || (x64 && !o.classes.mmx))
            return false;
        type = vir::Type::F64;
    } else {
        const auto bytes = integer_of_size(of.size);
        if (!bytes || is_scalable(of))
            return false;
        o.scalar = *bytes;
    }
    if (type != vir::Type::Void) {
        o.is_whole = true;
    } else {
        /* (on x86-64 of 4 or 8 bytes, as clang) */
        const uint32_t size = scalar_size(o.scalar);
        if (x64 && size < 4)
            return false;
        type = size == 8 ? vir::Type::F64 : vir::Type::F32;
    }
    o.type = type;
    o.kind = Kind::VectorRegister;
    return true;
}

/* a matching constraint ("0"): where that output is */
const char *AssemblyCode::constrain_tied(Operand &o)
{
    const uint32_t at = *o.classes.tied;
    if (at >= operands.size() || !operands[at].of.is_output)
        return "a matching asm constraint of this form";
    const Operand &out = operands[at];
    if (out.in_out)
        return "a matching asm constraint of this form";
    o.kind = out.kind;
    if (out.kind == Kind::Pair) {
        if (o.of.type != Type::Scalar && o.of.size != 16)
            return "a matching asm operand of another type";
        o.bits |= VIR_ASM_SVE_READ;
        return nullptr;
    }
    if (out.kind == Kind::X87)
        return constrain_x87(o, at);
    if (!out.is_result())
        return "a matching asm constraint of this form";
    if (out.is_whole) {
        if (o.of.type == Type::Scalar || o.of.size != out.of.size)
            return "a matching asm operand of another type";
        o.is_whole = true;
        o.type = out.type;
        return nullptr;
    }
    if (o.of.type == Type::Scalar) {
        o.scalar = o.of.scalar;
    } else if (is_wide_integer(o.of)) {
        o.scalar = out.scalar; /* (its low bytes) */
    } else if (const auto bytes = integer_of_size(o.of.size)) {
        o.scalar = *bytes;
    } else {
        return "a matching asm operand of another type";
    }
    o.type = out.type;
    return nullptr;
}

/* x86-64: st(0) or st(1), which the operand's object is loaded to and stored from.  An "f" input (any x87 register,
   clang's) is in st(0) where no other input is, and stays there below an output */
const char *AssemblyCode::constrain_x87(Operand &o, uint32_t at)
{
    const AssemblyOperand &of = o.of;
    if (statement.label_count)
        return "an x87 operand of asm goto";
    if (!is_float(of) && of.wide != WideKind::X87)
        return "an x87 asm operand of this type";
    bool is_below = o.classes.below_top;
    if (o.classes.tied) {
        is_below = operands[at].bits & VIR_ASM_X87_ST1;
    } else if (o.classes.any_x87 && !o.classes.top && !is_below) {
        if (of.is_output)
            return "an output in any x87 register";
        bool top = false, below = false;
        for (uint32_t i = 0; i < operands.size(); i++) {
            const Operand &other = operands[i];
            if (i == at)
                continue;
            if (other.of.is_output) {
                if (other.classes.below_top)
                    return "an \"f\" input with an output in st(1)";
                continue;
            }
            const bool is_placed = i < at && other.kind == Kind::X87;
            const bool placed_below = other.bits & VIR_ASM_X87_ST1;
            top |= other.classes.top || (is_placed && !placed_below);
            below |= other.classes.below_top || (is_placed && placed_below);
        }
        if (top && below)
            return "a third x87 input";
        is_below = top;
        if (!top)
            o.bits |= VIR_ASM_X87_KEPT;
    }
    uint32_t size = 10;
    if (of.size <= 8)
        size = static_cast<uint32_t>(of.size);
    o.kind = Kind::X87;
    o.bits |= size << 27;
    if (is_below)
        o.bits |= VIR_ASM_X87_ST1;
    if (!of.is_output || o.in_out)
        o.bits |= VIR_ASM_SVE_READ;
    if (of.is_output)
        o.bits |= VIR_ASM_INOUT;
    return nullptr;
}

/* where an input is that may be a constant */
void AssemblyCode::constrain_input(Operand &o)
{
    const Classes &c = o.classes;
    int64_t printed = 0;
    o.kind = Kind::Immediate;
    if (c.zero && o.of.constant && !*o.of.constant) {
        o.kind = Kind::Zero;
        o.printed = 0;
    } else if (fits_immediate(o.of, c, printed)) {
        o.printed = printed;
    } else if (c.in_register && fits_register(o.of)) {
        o.kind = Kind::Register;
    } else if (c.in_memory && (o.of.has_address || o.of.constant ||
                               o.of.type != Type::Scalar)) {
        o.kind = Kind::Memory;
    }
}

/* the operand's kind, and its register when the constraint names one: before any other takes a register, so that none
   takes that */
const char *AssemblyCode::constrain(Operand &o)
{
    static constexpr const char *of_type =
        "an asm register operand of this type";
    const auto at = static_cast<uint32_t>(&o - &operands[0]);
    Classes &c = o.classes;
    if (const char *why = bind_variable(o))
        return why;
    if (c.top || c.below_top || c.any_x87)
        return constrain_x87(o, at);
    if (c.tied)
        return constrain_tied(o);
    if (is_scalable(o.of) && (c.in_vector || c.predicate)) {
        if (statement.label_count)
            return "a scalable vector operand of asm goto";
        o.kind = Kind::Scalable;
        if (o.of.type == Type::ScalablePredicate)
            o.bits |= VIR_ASM_SVE_PREDICATE;
        if (!o.of.is_output || o.in_out)
            o.bits |= VIR_ASM_SVE_READ;
        if (o.of.is_output)
            o.bits |= VIR_ASM_INOUT;
        return nullptr;
    }
    /* (rdx:rax; two registers after each other on arm64, %H the second) */
    if ((c.pair && o.of.size <= 16) ||
        (is_arm64() && c.in_register && is_wide_integer(o.of))) {
        if (statement.label_count)
            return "a 16-byte register operand of asm goto";
        o.kind = Kind::Pair;
        if (!o.of.is_output || o.in_out)
            o.bits |= VIR_ASM_SVE_READ;
        if (o.of.is_output)
            o.bits |= VIR_ASM_INOUT;
        return fix_registers(o);
    }
    if (c.in_vector && !c.in_register) {
        if (!constrain_vector(o)) {
            if (!c.in_memory)
                return of_type;
            o.kind = Kind::Memory;
        } else if (x64 && statement.label_count && o.of.is_output) {
            /* (the way out of an asm goto stores general registers on x86-64) */
            return "a vector output of asm goto";
        }
    } else if (!o.of.is_output && c.immediate) {
        constrain_input(o);
        if (o.kind == Kind::Immediate && !o.printed &&
            (o.of.type != Type::Scalar || is_float(o.of)))
            return "an asm immediate that is not an integer constant";
    } else if (c.in_register && (fits_register(o.of) || !c.in_memory)) {
        o.kind = Kind::Register;
    } else if (c.in_memory) {
        o.kind = Kind::Memory;
    } else {
        return "an asm constraint of this form";
    }
    if (o.kind == Kind::Register) {
        if (!fits_register(o.of))
            return of_type;
        o.scalar = o.of.scalar;
        if (o.of.type != Type::Scalar)
            o.scalar = *integer_of_size(o.of.size);
        o.type = scalar_type(o.scalar);
        if (o.type == vir::Type::F32)
            o.type = vir::Type::I32;
        else if (o.type == vir::Type::F64)
            o.type = vir::Type::I64;
    }
    return fix_registers(o);
}

const char *AssemblyCode::fix_registers(Operand &o)
{
    if (o.kind == Kind::VectorRegister && o.classes.fixed_vector) {
        o.reg = *o.classes.fixed_vector;
        return fix(1U << o.reg, o, vector);
    }
    if ((o.kind != Kind::Register && o.kind != Kind::Pair) || !o.classes.fixed)
        return nullptr;
    o.reg = *o.classes.fixed;
    uint32_t registers = 1U << o.reg;
    if (o.kind == Kind::Pair && x64) {
        registers |= 1U << Rdx;
    } else if (o.kind == Kind::Pair) {
        if (o.reg > 27 || (o.reg >= 15 && o.reg <= 18))
            return "a register variable of 16 bytes in a register the "
                   "lowering uses";
        registers |= 2U << o.reg;
    }
    return fix(registers, o, general);
}

const char *AssemblyCode::fix(uint32_t registers, const Operand &o,
                              RegisterFile &file)
{
    const bool is_read = !o.of.is_output || o.in_out || o.classes.early;
    if ((file.clobbered & registers) ||
        (o.of.is_output && (file.written & registers)) ||
        (is_read && (file.read & registers)))
        return "two asm operands in one register";
    if (o.of.is_output)
        file.written |= registers;
    if (is_read)
        file.read |= registers;
    file.used |= registers;
    return nullptr;
}

static constexpr std::array<uint8_t, 12> x64_order = {
    Rax, Rcx, Rdx, Rsi, Rdi, R8, R9, Rbx, R13, R14, R15, R12};

/* x86-64: past the registers there are, an input that may be memory ("g", "rm", "xm") is (clang under the same
   pressure): of general registers the last ones first, of vector registers the last ones */
void AssemblyCode::relieve_pressure()
{
    int vectors = 14 - std::popcount(vector.clobbered & 0x3fffU), registers = 0;
    for (uint8_t reg : x64_order)
        if (!(general.used >> reg & 1) && (reg != R12 || !b.realigns_frame()))
            registers++;
    for (const Operand &o : operands) {
        if (o.classes.tied)
            continue;
        if (o.kind == Kind::VectorRegister &&
            (o.of.is_output || !o.classes.in_memory))
            vectors--;
        if (o.kind == Kind::Register && !o.classes.fixed)
            registers--;
    }
    for (Operand &o : operands)
        if (o.kind == Kind::VectorRegister && !o.of.is_output &&
            o.classes.in_memory && !o.classes.tied && vectors-- <= 0 &&
            (o.of.has_address || o.of.type == Type::Scalar))
            o.kind = Kind::Memory;
    for (uint32_t i = operands.size(); i-- > 0 && registers < 0;) {
        Operand &o = operands[i];
        if (o.kind != Kind::Register || o.of.is_output || o.classes.tied ||
            o.classes.fixed || !o.classes.in_memory)
            continue;
        o.kind = Kind::Memory;
        registers++;
    }
}

const char *AssemblyCode::plan(const AssemblyStatement &written)
{
    statement = written;
    /* (a descriptor's index is a byte) */
    if (written.operands.size() + written.label_count > 255)
        return "more than 255 asm operands and labels";
    for (const char *clobber : written.clobbers)
        if (!asm_clobber(target, clobber, general.clobbered, vector.clobbered))
            return "an asm clobber of this register";
    /* (x86-64: the stack and frame pointers, r10 and r11 the lowering's, and xmm14 and xmm15; arm64's v8-v15 are
       callee-saved) */
    general.used = general.clobbered;
    vector.used = vector.clobbered | 0xff00U;
    if (x64) {
        general.used |= 1U << Rsp | 1U << Rbp | 1U << R10 | 1U << R11;
        vector.used = vector.clobbered | 0xc000U;
    }
    for (const AssemblyOperand &o : written.operands) {
        Operand made;
        made.of = o;
        made.in_out = o.is_output && strchr(o.constraint, '+');
        operands.push_back(made);
    }
    if (const char *why = choose_alternative())
        return why;
    for (Operand &o : operands)
        if (const char *why = constrain(o))
            return why;
    if (x64)
        relieve_pressure();
    return nullptr;
}

/* ---------------- operands ---------------- */

AssemblyCode::Needs AssemblyCode::needs(uint32_t operand) const
{
    const Operand &o = operands[operand];
    if (o.printed)
        return Needs::Nothing;
    if (o.of.type != Type::Scalar)
        return Needs::Object;
    if (o.of.is_output) {
        if (o.kind == Kind::Memory)
            return Needs::Object;
        return Needs::Place;
    }
    if (o.kind == Kind::Memory && o.of.has_address)
        return Needs::Object;
    return Needs::Value;
}

/* the address of a slot of `size` bytes with the scalar v */
Value AssemblyCode::in_memory(const Operand &o, Value v, uint32_t size)
{
    const Value slot = b.slot(size, size);
    b.store({.address = slot, .scalar = o.of.scalar, .align = size}, v);
    return slot;
}

/* the scalar v of o's in a register of `type` */
Value AssemblyCode::to_register(const Operand &o, Value v, vir::Type type)
{
    const bool is_integer = !scalar_is_float(o.scalar);
    const bool to_float = type == vir::Type::F32 || type == vir::Type::F64;
    if (is_integer == !to_float)
        return v;
    if (o.scalar == Scalar::Ptr)
        v = b.convert(v, Scalar::Ptr, Scalar::U64);
    return b.bitcast(v, type);
}

/* the scalar that a register has */
Value AssemblyCode::from_register(const Operand &o, Value v)
{
    if (o.in_register)
        return b.convert(v, *o.in_register, o.scalar);
    if (scalar_is_float(o.scalar)) {
        if (v.type == scalar_type(o.scalar))
            return v;
        return b.bitcast(v, scalar_type(o.scalar));
    }
    if (v.type == vir::Type::F32)
        return b.bitcast(v, vir::Type::I32);
    if (v.type != vir::Type::F64)
        return v;
    v = b.bitcast(v, vir::Type::I64);
    if (o.scalar == Scalar::Ptr)
        v = b.convert(v, Scalar::U64, Scalar::Ptr);
    return v;
}

/* (VIR has no volatile access of 16 bytes: two of 8, through a slot) */
Value AssemblyCode::load_whole(const Operand &o, vir::Type type)
{
    Place from = o.place;
    from.scalar = Scalar::F64;
    if (type == vir::Type::F64)
        return b.load(from);
    if (!from.is_volatile)
        return b.load_vector(from.address, type, from.align);
    from.scalar = Scalar::U64;
    from.align = std::min(from.align, 8U);
    const Value slot = b.slot(16, 16);
    for (int64_t at : {0, 8}) {
        Place part = from;
        part.address = b.offset(from.address, at);
        b.store(
            {.address = b.offset(slot, at), .scalar = Scalar::U64, .align = 8},
            b.load(part));
    }
    return b.load_vector(slot, type, 16);
}

void AssemblyCode::store_whole(const Operand &o, Value v)
{
    Place to = o.place;
    to.scalar = Scalar::F64;
    if (v.type == vir::Type::F64) {
        b.store(to, v);
        return;
    }
    if (!to.is_volatile) {
        b.store_vector(to.address, v, to.align);
        return;
    }
    to.scalar = Scalar::U64;
    to.align = std::min(to.align, 8U);
    const Value slot = b.slot(16, 16);
    b.store_vector(slot, v, 16);
    for (int64_t at : {0, 8}) {
        Place part = to;
        part.address = b.offset(to.address, at);
        b.store(part, b.load({.address = b.offset(slot, at),
                              .scalar = Scalar::U64,
                              .align = 8}));
    }
}

/* a constant's number, an address constant's symbol, or what may be one when its code is made (late-errors.cpp) */
void AssemblyCode::immediate_value(Operand &o, Value v)
{
    if (o.of.scalar != Scalar::Ptr) {
        const Scalar open =
            asm_open_scalar(target, o.classes.letters.data(), o.of.scalar);
        o.bits = asm_open_bits(o.of.scalar);
        o.value = b.convert(b.convert(v, o.of.scalar, open), open, Scalar::I64);
        return;
    }
    uint64_t number = 0;
    if (b.constant_bits(v, number)) {
        o.value = b.integer(vir::Type::I64, static_cast<int64_t>(number));
        return;
    }
    o.value = b.constant_address(v);
    if (!b.is_constant(o.value))
        o.bits = asm_open_bits(Scalar::Ptr);
}

void AssemblyCode::give(uint32_t operand, Value value)
{
    Operand &o = operands[operand];
    switch (o.kind) {
    case Kind::Immediate:
        immediate_value(o, value);
        return;
    case Kind::Memory:
    case Kind::X87:
        o.value = in_memory(o, value, 8);
        return;
    case Kind::Pair: {
        /* (the high half of a narrower integer is unspecified in clang and GCC; here 0) */
        o.value = b.slot(16, 16);
        b.store({.address = o.value, .scalar = Scalar::U64, .align = 16},
                b.convert(value, o.of.scalar, Scalar::U64));
        b.store({.address = b.offset(o.value, 8),
                 .scalar = Scalar::U64,
                 .align = 8},
                b.integer(vir::Type::I64, 0));
        return;
    }
    default:
        break;
    }
    if (o.kind == Kind::Register && !o.classes.tied && !o.classes.fixed &&
        o.classes.immediate && o.of.scalar == Scalar::Ptr &&
        strpbrk(o.classes.letters.data(), "isgS")) {
        /* (the template prints the address, symbol and offset; WebAssembly's does not) */
        const Value address = b.constant_address(value);
        if (!(vir::target_is_wasm(target) && o.classes.in_register) &&
            b.asm_address_is_symbol(unit, address)) {
            o.kind = Kind::Immediate;
            o.value = address;
            return;
        }
    }
    o.value = value;
    if (!o.classes.tied)
        o.value = to_register(o, value, o.type);
}

void AssemblyCode::give(uint32_t operand, const Place &place)
{
    Operand &o = operands[operand];
    o.place = place;
    switch (o.kind) {
    case Kind::X87:
        if (o.of.type == Type::Scalar) {
            /* (through a slot, so that the variable needs no memory) */
            o.slot = b.slot(8, 8);
            if (o.in_out)
                b.store({.address = o.slot, .scalar = o.of.scalar, .align = 8},
                        b.load(place));
            o.value = o.slot;
            return;
        }
        [[fallthrough]];
    case Kind::Memory:
    case Kind::Pair:
    case Kind::Scalable:
        o.value = place.address;
        if (x64 && o.kind == Kind::Memory)
            o.value = b.constant_address(place.address);
        return;
    default:
        break;
    }
    const bool is_read = !o.of.is_output || o.in_out;
    if (o.is_whole) {
        if (is_read)
            o.value = load_whole(o, o.type);
        return;
    }
    if (o.of.type != Type::Scalar)
        o.place.scalar = o.scalar;
    if (!is_read)
        return;
    o.value = b.load(o.place);
    if (!o.classes.tied)
        o.value = to_register(o, o.value, o.type);
}

/* the template prints the operand: %N, %[name], each with a modifier letter or without */
bool AssemblyCode::is_printed(uint32_t operand) const
{
    const std::string_view name = operands[operand].of.name;
    const char *text = statement.text;
    frontend::AssemblyReference reference;
    while (frontend::assembly_reference_next(text, reference)) {
        if (!reference.name && reference.number == operand)
            return true;
        if (reference.length &&
            name == std::string_view(reference.name, reference.length))
            return true;
    }
    return false;
}

/* a narrower integer input is extended to its output's width, with zeros, a signed one's too; of a wider one, the
   output is the low part of its register, which the template cannot name then ([impl.clang]) */
const char *AssemblyCode::match(Operand &o)
{
    if (o.is_whole || o.kind == Kind::X87 || o.kind == Kind::Pair)
        return nullptr;
    Operand &out = operands[*o.classes.tied];
    const uint32_t from = scalar_size(o.scalar), to = scalar_size(out.scalar);
    const bool is_integer = !scalar_is_float(o.scalar) &&
                            !scalar_is_float(out.scalar) &&
                            o.kind == Kind::Register;
    if (!is_integer || scalar_type(o.scalar) == out.type) {
        if (from != to && !(is_integer && from <= 4 && to <= 4))
            return "a matching asm operand of another type";
        o.value = to_register(o, o.value, out.type);
        if (out.type == vir::Type::Ptr && o.value.type == vir::Type::I64)
            o.value = b.convert(o.value, Scalar::U64, Scalar::Ptr);
        else if (out.type == vir::Type::I64 && o.value.type == vir::Type::Ptr)
            o.value = b.convert(o.value, Scalar::Ptr, Scalar::U64);
        return nullptr;
    }
    if (from > to) {
        if (statement.label_count || is_printed(*o.classes.tied))
            return "an asm input wider than the output it matches";
        out.type = scalar_type(o.scalar);
        out.in_register = o.scalar;
        return nullptr;
    }
    Scalar bits = o.scalar;
    if (scalar_is_signed(bits))
        bits = *integer_of_size(from);
    /* (the bits above a char's or short's width cleared first) */
    o.value = b.convert(o.value, o.scalar, bits);
    o.value = b.convert(o.value, bits, out.scalar);
    return nullptr;
}

/* ---------------- registers ---------------- */

/* arm64: leaves the vector operands that may be in any register to the allocator, so a value stays where it is: an
   intrinsic of <arm_neon.h> is such a statement.  The others keep a register of their own, as every one of a statement
   whose output is written before its inputs are read: a register variable's, v0-v7 ("x", "y"), an input an output
   shares, one of several outputs (the results of `proj`) */
void AssemblyCode::leave_registers()
{
    uint32_t results = 0;
    for (const Operand &o : operands) {
        if (o.kind == Kind::Scalable)
            return; /* (their registers are the lowering's to load) */
        if (!o.is_result())
            continue;
        results++;
        if (o.kind == Kind::VectorRegister && o.classes.early)
            return;
    }
    for (uint32_t i = 0; i < operands.size(); i++) {
        Operand &o = operands[i];
        if (o.kind != Kind::VectorRegister || o.classes.low ||
            o.classes.fixed_vector || o.classes.tied)
            continue;
        bool is_shared = o.of.is_output && (results > 1 || (o.in_out && i));
        for (const Operand &other : operands)
            is_shared |= o.of.is_output && other.classes.tied == i;
        if (!is_shared)
            o.bits = VIR_ASM_ANY_REGISTER;
    }
}

/* a general register no operand has and the asm does not clobber; one of the four from `first` up when it is given.
   x86-64's r12, a realigned frame's base, is the last */
uint32_t AssemblyCode::take(uint32_t first)
{
    uint32_t count = 29, from = 0;
    if (first) {
        from = first;
        count = 4;
    } else if (x64) {
        count = x64_order.size();
    }
    for (uint32_t i = 0; i < count; i++) {
        uint32_t reg = from + i;
        if (x64)
            reg = x64_order[i];
        /* (x16-x18: the linker's, the lowering's and the platform's) */
        if ((!x64 && reg >= 16 && reg <= 18) || (general.used >> reg & 1) ||
            (x64 && reg == R12 && b.realigns_frame()))
            continue;
        general.used |= 1U << reg;
        return reg;
    }
    return no_register;
}

/* ... a vector register, v16-v30 before v0-v7; low: of the latter */
uint32_t AssemblyCode::take_vector(bool low)
{
    const uint32_t count = x64 ? 14 : 23;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t reg = i;
        if (!x64)
            reg = i < 15 ? 16 + i : i - 15;
        if ((!low || reg < 8) && !(vector.used >> reg & 1)) {
            vector.used |= 1U << reg;
            return reg;
        }
    }
    return no_register;
}

/* ... two after each other, the first */
uint32_t AssemblyCode::take_pair()
{
    for (uint32_t reg = 0; reg < 28; reg += 2)
        if ((reg < 16 || reg > 18) && !(general.used >> reg & 3)) {
            general.used |= 3U << reg;
            return reg;
        }
    return no_register;
}

static constexpr const char *out_of_registers =
    "more asm operands than registers";

const char *AssemblyCode::assign_vector(Operand &o)
{
    if (o.bits & VIR_ASM_ANY_REGISTER) {
        o.reg = vir::VirRegisterNone;
        return nullptr;
    }
    if (o.reg != no_register) {
        o.bits = asm_vector_stand_in_bits(target, o.reg);
        vector.clobbered |= 1U << o.reg;
    }
    if (o.reg == no_register || o.bits)
        o.reg = take_vector(o.classes.low);
    if (o.reg == no_register)
        return out_of_registers;
    o.reg = vir::register_make(1, static_cast<uint8_t>(o.reg));
    return nullptr;
}

/* a register for every operand that the constraint gave none */
const char *AssemblyCode::assign_registers()
{
    /* (a statement that names r12, a realigned frame's base, addresses locals by register) */
    const bool names_r12 = (general.clobbered | general.used) >> R12 & 1;
    uint32_t predicates = 0; /* p0-p7: none of VIR's */
    for (Operand &o : operands) {
        switch (o.kind) {
        case Kind::Immediate:
        case Kind::Zero:
        case Kind::OutputSlot:
            continue;
        case Kind::VectorRegister:
            if (!o.classes.tied)
                if (const char *why = assign_vector(o))
                    return why;
            continue;
        case Kind::Register:
            if (o.classes.tied)
                continue;
            if (o.reg != no_register) {
                o.bits = asm_stand_in_bits(target, o.reg);
                if (!o.bits)
                    continue;
                general.clobbered |= 1U << o.reg;
            }
            break;
        case Kind::Memory:
            if (x64 && b.asm_address_is_direct(unit, o.value, names_r12))
                continue;
            break;
        case Kind::Pair: {
            if (x64)
                break;
            uint32_t low = o.reg;
            if (o.classes.tied)
                low = operands[*o.classes.tied].bits >> 27;
            else if (low == no_register)
                low = take_pair();
            if (low == no_register)
                return out_of_registers;
            o.bits |= low << 27;
            general.clobbered |= 3U << low;
            break;
        }
        case Kind::Scalable: {
            uint32_t number = 0;
            if (o.bits & VIR_ASM_SVE_PREDICATE) {
                number = predicates++;
                if (number >= 8)
                    return "more than 8 predicate asm operands";
            } else {
                number = take_vector(false);
                if (number == no_register)
                    return out_of_registers;
                vector.clobbered |= 1U << number;
            }
            o.bits |= number << 27;
            break;
        }
        case Kind::X87:
            break;
        }
        o.reg = take(o.classes.first);
        if (o.reg == no_register)
            return out_of_registers;
    }
    for (Operand &o : operands)
        if (o.classes.tied &&
            (o.kind == Kind::Register || o.kind == Kind::VectorRegister)) {
            o.reg = operands[*o.classes.tied].reg;
            o.bits = operands[*o.classes.tied].bits;
        }
    return nullptr;
}

/* ---------------- the instruction ---------------- */

/* what the back end stored of o's register on a way out */
Value AssemblyCode::slot_value(const Operand &o)
{
    if (o.is_whole && o.type != vir::Type::F64)
        return b.load_vector(o.slot, o.type, 16);
    Scalar held = Scalar::U64;
    if (o.type == vir::Type::F64)
        held = Scalar::F64;
    else if (o.type == vir::Type::F32)
        held = Scalar::F32;
    else if (o.type == vir::Type::Ptr)
        held = Scalar::Ptr;
    else if (o.type == vir::Type::I32)
        held = Scalar::U32;
    return b.load({.address = o.slot, .scalar = held, .align = 16});
}

/* asm goto: a register output goes through a slot, its register an in-out operand and the slot's address another,
   which the back end stores it to on every way out */
const char *AssemblyCode::output_slots()
{
    for (Operand &o : operands) {
        if (!o.is_result())
            continue;
        o.slot = b.slot(16, 16);
        o.slot_register = take();
        if (o.slot_register == no_register)
            return out_of_registers;
        if (o.in_out)
            continue;
        /* an input in the same register, tied to the output or put there by a letter: what the register holds on
           entry */
        bool from_input = false;
        for (const Operand &other : operands)
            if (!other.of.is_output && other.reg == o.reg &&
                other.kind == o.kind) {
                o.value = other.value;
                from_input = true;
            }
        if (!from_input)
            o.value = slot_value(o);
    }
    return nullptr;
}

void AssemblyCode::add_word(uint32_t operand, uint32_t reg, Kind kind,
                            uint32_t bits)
{
    words.push_back(
        vir_asm_descriptor(operand, reg, static_cast<uint32_t>(kind)) | bits);
}

/* the instruction's words (SPEC-vir.md 8.6): the results, then the operands read, then what is clobbered */
const char *AssemblyCode::describe()
{
    words.push_back(0);
    words.push_back(0);
    uint32_t results = 0, inputs = 0;
    const bool has_slots = statement.label_count;
    for (uint32_t i = 0; i < operands.size(); i++) {
        const Operand &o = operands[i];
        /* (rdx:rax, which the lowering loads and stores around a pair) */
        if (x64 && o.kind == Kind::Pair)
            general.clobbered |= 1U << Rax | 1U << Rdx;
        if (!o.is_result())
            continue;
        if (o.kind == Kind::Register)
            general.clobbered |= 1U << o.reg;
        else if (!(o.bits & VIR_ASM_ANY_REGISTER))
            vector.clobbered |= 1U << vir::register_number(o.reg);
        if (has_slots)
            continue;
        add_word(i, o.reg, o.kind, o.bits);
        results++;
        result_type = o.type;
    }
    for (uint32_t i = 0; i < operands.size(); i++) {
        const Operand &o = operands[i];
        if (o.is_result() && !o.in_out && !has_slots)
            continue;
        uint32_t bits = o.bits;
        if (o.is_result())
            bits |= VIR_ASM_INOUT;
        add_word(i, o.reg, o.kind, bits);
        words.push_back(o.value.id);
        inputs++;
        if (o.is_result() && has_slots) {
            add_word(i, o.slot_register, Kind::OutputSlot, 0);
            words.push_back(o.slot.id);
            inputs++;
        }
    }
    if (inputs > vir::REGISTER_CONSTRAINT_MAX)
        return "more asm inputs than the allocator takes";
    words[0] = results;
    words[1] = inputs;
    /* (arm64's x19-x28 in an operand: the prologue saves them) */
    if (!x64)
        general.clobbered |= general.used & 0x1ff80000U;
    words.push_back(general.clobbered);
    words.push_back(vector.clobbered);
    if (results > 1)
        result_type = vir::Type::Multi;
    return nullptr;
}

void AssemblyCode::write(const Operand &o, Value v)
{
    if (o.is_whole)
        store_whole(o, v);
    else
        b.store(o.place, from_register(o, v));
}

void AssemblyCode::write_results(Value made)
{
    /* (every result right behind the asm, before what is made of one) */
    common::Owned<common::vector<Value>> values;
    for (const Operand &o : operands) {
        if (!o.is_result())
            continue;
        Value v = made;
        if (result_type == vir::Type::Multi)
            v = b.asm_result(made, o.type, values.size());
        values.push_back(v);
    }
    uint32_t next = 0;
    for (const Operand &o : operands)
        if (o.is_result())
            write(o, values[next++]);
    for (const Operand &o : operands)
        if (o.kind == Kind::X87 && o.slot.id)
            b.store(
                o.place,
                b.load({.address = o.slot, .scalar = o.of.scalar, .align = 8}));
}

/* the template `text` is `what`, but for blanks around it and semicolons behind */
static bool is_template(const char *text, std::string_view what)
{
    text += strspn(text, " \t\n");
    if (strncmp(text, what.data(), what.size()) != 0)
        return false;
    text += what.size();
    return !text[strspn(text, " \t\n;")];
}

/* a statement without operands that clobbers memory at most, whose template is empty or one of x86-64's instructions
   that VIR has as a barrier: that */
bool AssemblyCode::barrier()
{
    struct Instruction {
        std::string_view text;
        vir::BarrierKind kind;
    };
    static constexpr auto instructions = std::to_array<Instruction>({
        {.text = "", .kind = vir::BarrierKind::Compiler},
        {.text = "int3", .kind = vir::BarrierKind::Int3},
        {.text = "ud2", .kind = vir::BarrierKind::Ud2},
        {.text = "pause", .kind = vir::BarrierKind::Pause},
        {.text = "nop", .kind = vir::BarrierKind::Nop},
    });
    if (!operands.empty() || statement.label_count)
        return false;
    bool has_memory = false;
    for (const char *clobber : statement.clobbers) {
        if (!strcmp(clobber, "memory"))
            has_memory = true;
        else if (strcmp(clobber, "cc") != 0)
            return false;
    }
    for (const Instruction &i : instructions) {
        if (!is_template(statement.text, i.text))
            continue;
        /* (without the clobber an empty one is still an effect, but not on memory) */
        if (i.text.empty() ? !has_memory : !x64)
            return false;
        b.barrier(i.kind);
        return true;
    }
    return false;
}

const char *AssemblyCode::finish()
{
    if (barrier())
        return nullptr;
    for (Operand &o : operands) {
        if (o.printed)
            o.value = b.integer(vir::Type::I64, *o.printed);
        if (o.classes.tied)
            if (const char *why = match(o))
                return why;
    }
    if (is_arm64() && !statement.label_count && !vector.clobbered)
        leave_registers();
    if (const char *why = assign_registers())
        return why;
    if (statement.label_count)
        if (const char *why = output_slots())
            return why;
    if (const char *why = describe())
        return why;
    if (!statement.label_count) {
        write_results(b.inline_assembly(statement.number, words.data(),
                                        words.size(), result_type));
        return nullptr;
    }
    for (uint32_t i = 0; i <= statement.label_count; i++)
        ways_out.push_back(b.label());
    b.inline_assembly_goto(statement.number, words.data(), words.size(),
                           ways_out.data(), statement.label_count + 1);
    return nullptr;
}

void AssemblyCode::enter(uint32_t way_out)
{
    b.place_alone(ways_out[way_out]);
    for (const Operand &o : operands)
        if (o.is_result())
            write(o, slot_value(o));
}

} // namespace codegen::gen

} // extern "C++"
