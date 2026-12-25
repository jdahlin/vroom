/*
 * inline-assembly.cpp: [ext:gnu_asm_statements] (GCC manual 6.47) operands in a
 * general or vector register, in memory or a constant, and asm goto.  The
 * registers are fixed here, so that no operand's choice is left to the
 * register allocator.  What a constraint asks for beyond that is refused.
 */
#include "inline-assembly.h"

#include <array>
#include <string.h>

#include "frontend/cplusplus/owned.h"
#include "vir/register-allocation.h"

namespace cplusplus::sema2
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Scalar;
using codegen::gen::Value;

AssemblyLowering::AssemblyLowering(Lowering &lowering, FunctionBuilder &b,
                                   Statement written)
    : lowering(lowering), b(b), target(lowering.back_end.target()),
      x64(target == vir::Target::X8664linux), at(written.where()),
      assembly(written.assembly())
{
}

/* false, for the caller to return */
bool AssemblyLowering::refuse(const char *what)
{
    lowering.refuse(at, "ext:gnu_asm_statements", what);
    return false;
}

static bool one_of(const char *letters, char letter)
{
    return letter && strchr(letters, letter);
}

/* the conditions of a flag output "=@cc<cond>" (GCC manual 6.48.2.4): the
   x86 condition codes, each with its negations */
static bool flag_condition(const char *text)
{
    static constexpr std::array<const char *, 30> conditions = {
        "a",  "ae",  "b",  "be",  "c",  "e",   "g",  "ge",  "l",  "le",
        "o",  "p",   "s",  "z",   "na", "nae", "nb", "nbe", "nc", "ne",
        "ng", "nge", "nl", "nle", "no", "np",  "ns", "nz",  "pe", "po"};
    bool known = false;
    for (const char *condition : conditions)
        known = known || !strcmp(text, condition);
    return known;
}

static Optional<Scalar> integer_of_size(uint64_t size)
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
        return none_value;
    }
}

/* the statement as the code generator prints it: its number */
uint32_t AssemblyLowering::record()
{
    const Context &context = lowering.context;
    /* the strings in one buffer, which grows: spans of it once all are in */
    OwnedBuffer pool;
    OwnedArray<size_t> ends;
    AssemblyForm form = assembly.form();
    context.characters(form.text, pool.get());
    ends.append(pool.size());
    for (AssemblyPart part : assembly.parts()) {
        if (part.operand && !(part.name == Name(0))) {
            size_t length = 0;
            const char *name = context.spelling(part.name, &length);
            common::buffer_append(pool.get(), name, length);
        }
        ends.append(pool.size());
        context.characters(part.constraint, pool.get());
        ends.append(pool.size());
    }
    BackEnd::AssemblyText text{.text = {pool.data(), ends[0]},
                               .volatile_ = form.volatile_,
                               .inline_ = form.inline_,
                               .extended = form.extended};
    OwnedArray<BackEnd::AssemblyOperand> written_operands;
    OwnedArray<CheckedSpan<const char>> clobbers;
    OwnedArray<uint32_t> labels;
    uint32_t next = 0;
    for (AssemblyPart part : assembly.parts()) {
        CheckedSpan<const char> name(pool.data() + ends[next],
                                     ends[next + 1] - ends[next]);
        CheckedSpan<const char> constraint(pool.data() + ends[next + 1],
                                           ends[next + 2] - ends[next + 1]);
        next += 2;
        switch (part.kind) {
        case AssemblyPartKind::Label:
            labels.append(lowering.label_number(*part.label));
            break;
        case AssemblyPartKind::Clobber:
            clobbers.append(constraint);
            break;
        case AssemblyPartKind::Output:
            text.outputs++;
            [[fallthrough]];
        case AssemblyPartKind::Input: {
            BackEnd::AssemblyOperand made{.name = name,
                                          .constraint = constraint};
            Type type = part.operand->type();
            if (type.as_vector())
                made.vector = true;
            else if (auto scalar = lowering.scalar_of(type))
                made.scalar = *scalar;
            else if (auto layout = context.layout(type))
                made.scalar =
                    integer_of_size(layout->size).value_or(Scalar::I64);
            written_operands.append(made);
            break;
        }
        }
    }
    label_count = labels.size();
    return lowering.back_end.assembly(text, written_operands, clobbers, labels);
}

bool AssemblyLowering::clobber(const AssemblyPart &part)
{
    OwnedBuffer name;
    lowering.context.characters(part.constraint, name.get());
    common::buffer_append(name.get(), "", 1);
    /* ("unwind": the asm may throw, and has no unwind edge here) */
    if (!strcmp(name.data(), "unwind"))
        return refuse("an asm that may unwind");
    if (!codegen::gen::asm_clobber(target, name.data(), clobbered,
                                   clobbered_vector))
        return refuse("an asm clobber of this register");
    return true;
}

bool AssemblyLowering::in_one_register(const Operand &operand)
{
    auto layout = lowering.context.layout(operand.expression.type());
    return layout && layout->size <= 8;
}

/* the letters of `constraint`, after an output's = or + */
bool AssemblyLowering::constraint_classes(const char *constraint, Operand &made,
                                          Classes &classes)
{
    const char *registers = "rpg", *memory = "mQog", *vectors = "wxy";
    const char *immediates = "iInJKLMNsg";
    if (x64) {
        registers = "rqRQg";
        memory = "mogV";
        vectors = "xv";
        immediates = "inIJKLMNOeZsg";
    }
    static constexpr const char *register_letters = "abcdSD";
    static constexpr std::array<uint8_t, 6> register_numbers = {0, 3, 1,
                                                                2, 6, 7};
    for (const char *c = constraint; *c; c++) {
        if (*c == '&') {
            made.early = true;
        } else if (*c == '%') {
            /* (commutative) */
        } else if (*c == ',') {
            /* alternatives ("r,m"): the operand may take any of them, as
               the union of their classes ("rm") where no other operand's
               alternative depends on its choice */
            classes.alternatives = true;
        } else if (*c >= '0' && *c <= '9' && !made.output) {
            uint32_t number =
                made.tied.value_or(0) * 10 + static_cast<uint32_t>(*c - '0');
            if (number >= operands.size())
                return refuse("a matching asm constraint of this form");
            made.tied = number;
        } else if (!x64 && c[0] == 'U' && c[1] == 'm' && c[2]) {
            classes.in_memory = true;
            c += 2;
        } else if (x64 && one_of(register_letters, *c)) {
            classes.fixed = register_numbers[static_cast<size_t>(
                strchr(register_letters, *c) - register_letters)];
            classes.in_register = true;
        } else if (x64 && *c == 'A' && in_one_register(made)) {
            /* [impl.clang]: rdx:rax for a value of two registers, of one
               rax alone */
            classes.fixed = register_numbers[0];
            classes.in_register = true;
        } else if (x64 && made.output && !strncmp(c, "@cc", 3) &&
                   flag_condition(c + 3)) {
            /* the condition into a register (the back end's setcc) */
            if (label_count)
                return refuse("a flag output of asm goto");
            classes.in_register = true;
            break;
        } else if (x64 && c[0] == 'W' && c[1] == 's') {
            /* a symbol's address (+ offset), printed without a '$' */
            classes.immediate = true;
            c++;
        } else if (!x64 && *c == 'Z') {
            classes.immediate = true;
        } else if (one_of(registers, *c) || one_of(memory, *c) ||
                   one_of(vectors, *c) || one_of(immediates, *c)) {
            classes.in_register = classes.in_register || one_of(registers, *c);
            classes.in_memory = classes.in_memory || one_of(memory, *c);
            classes.immediate = classes.immediate || one_of(immediates, *c);
            if (one_of(vectors, *c)) {
                classes.in_vector = true;
                made.low = !x64 && *c != 'w';
            }
        } else {
            return refuse("an asm constraint of this form");
        }
    }
    return true;
}

/* a matching constraint ("0"): the register of that output */
bool AssemblyLowering::matching_kind(Operand &made)
{
    const Operand &out = operands[*made.tied];
    if (!out.is_result() || out.in_out)
        return refuse("a matching asm constraint of this form");
    made.kind = out.kind;
    return true;
}

/* where an input is that may be a constant */
bool AssemblyLowering::input_kind(const char *constraint,
                                  const Classes &classes, Operand &made)
{
    Type type = made.expression.type();
    auto scalar = lowering.scalar_of(type);
    if (scalar && *scalar != Scalar::Ptr &&
        !codegen::gen::scalar_is_float(*scalar)) {
        auto held = lowering.constant(made.expression);
        if (held) {
            const bool taken = codegen::gen::asm_immediate(
                target, constraint, *held,
                codegen::gen::asm_constant_bits(*scalar), made.printed);
            if (!x64 && !*held && strchr(constraint, 'Z'))
                made.kind = Kind::Zero;
            else if (taken)
                made.kind = Kind::Immediate;
            else if (!classes.in_register)
                return refuse("an asm immediate out of its constraint's "
                              "range");
            return true;
        }
    }
    if (classes.in_register)
        return true;
    if (scalar && *scalar == Scalar::Ptr) {
        made.kind = Kind::Immediate;
        return true;
    }
    if (classes.in_memory && !made.expression.is_prvalue()) {
        made.kind = Kind::Memory;
        return true;
    }
    return refuse("an asm immediate that is not an integer constant");
}

bool AssemblyLowering::fix_register(uint32_t reg, Operand &made)
{
    made.reg = reg;
    uint32_t bit = 1U << reg;
    bool is_read = !made.output || made.in_out || made.early;
    if ((clobbered & bit) || (made.output && (written & bit)) ||
        (is_read && (read & bit)))
        return refuse("two asm operands in one register");
    if (made.output)
        written |= bit;
    if (is_read)
        read |= bit;
    used |= bit;
    return true;
}

/* [ext:gnu_asm_labels] (GCC manual 6.48.5.2): an operand that is a local
   register variable is in its register */
bool AssemblyLowering::variable_register(const Operand &made, Classes &classes)
{
    Expression named = made.expression;
    if (named.kind() == ExpressionKind::LvalueToRvalue)
        named = named.operand();
    auto declared = named.declaration();
    if (!declared)
        return true;
    auto variable = declared->as_variable();
    if (!variable || variable->storage_duration() != StorageDuration::Automatic)
        return true;
    auto label = variable->symbol_attributes().asm_label;
    if (!label)
        return true;
    auto number = lowering.context.general_register(*label);
    if (!number || made.kind == Kind::VectorRegister)
        return refuse("a register variable not in a general register");
    if (classes.fixed && *classes.fixed != *number)
        return refuse("a register variable under a constraint of another "
                      "register");
    classes.fixed = *number;
    return true;
}

/* the operand's kind, and its register when the constraint names one: before
   any other takes a register, so that none takes that */
bool AssemblyLowering::constrain(const AssemblyPart &part)
{
    OwnedBuffer text;
    lowering.context.characters(part.constraint, text.get());
    common::buffer_append(text.get(), "", 1);
    const char *constraint = text.data();
    Operand made{.expression = *part.operand,
                 .output = part.kind == AssemblyPartKind::Output};
    if (made.output) {
        made.in_out = *constraint == '+';
        constraint++;
    }
    Classes classes;
    if (!constraint_classes(constraint, made, classes))
        return false;
    /* alternatives are chosen together across the operands (one column of
       all the constraints): a union of classes per operand can pair "r"
       with "m" where no column does, so only one operand may have
       alternatives and none of those may be tied */
    if (classes.alternatives) {
        if (made.tied || with_alternatives)
            return refuse("asm alternatives that depend on each other");
        with_alternatives = true;
    }
    if (made.tied) {
        if (!matching_kind(made))
            return false;
    } else if (classes.in_vector && !classes.in_register) {
        made.kind = Kind::VectorRegister;
    } else if (!made.output && classes.immediate) {
        if (!input_kind(constraint, classes, made))
            return false;
    } else if (classes.in_memory && !classes.in_register) {
        made.kind = Kind::Memory;
    } else if (!classes.in_register) {
        return refuse("an asm constraint of this form");
    }
    /* (the way out of an asm goto stores general registers on x86-64) */
    if (x64 && label_count && made.output && made.kind == Kind::VectorRegister)
        return refuse("a vector output of asm goto");
    if ((made.kind == Kind::Register || made.kind == Kind::VectorRegister) &&
        !variable_register(made, classes))
        return false;
    if (classes.fixed && made.kind == Kind::Register &&
        !fix_register(*classes.fixed, made))
        return false;
    operands.append(made);
    return true;
}

/* a general register no operand has and the asm does not clobber, in the
   order the C front end's lowering takes them */
uint32_t AssemblyLowering::take()
{
    if (x64) {
        static constexpr std::array<uint8_t, 11> order = {0, 1, 2,  6,  7, 8,
                                                          9, 3, 13, 14, 15};
        for (uint8_t reg : order)
            if (!(used & (1U << reg))) {
                used |= 1U << reg;
                return reg;
            }
        return no_register;
    }
    for (uint32_t reg = 0; reg < 29; reg++) {
        /* (x16-x18: the linker's, the lowering's and the platform's) */
        if (reg >= 16 && reg <= 18)
            continue;
        if (!(used & (1U << reg))) {
            used |= 1U << reg;
            return reg;
        }
    }
    return no_register;
}

uint32_t AssemblyLowering::take_vector(bool low)
{
    static constexpr std::array<uint8_t, 23> a64_order = {
        16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27,
        28, 29, 30, 0,  1,  2,  3,  4,  5,  6,  7};
    uint32_t count = a64_order.size();
    if (x64)
        count = 14;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t reg = i;
        if (!x64)
            reg = a64_order[i];
        if ((!low || reg < 8) && !(used_vector & (1U << reg))) {
            used_vector |= 1U << reg;
            return reg;
        }
    }
    return no_register;
}

/* a constant's number, or an address constant's symbol */
bool AssemblyLowering::immediate_operand(Operand &made)
{
    auto scalar = lowering.scalar_of(made.expression.type());
    if (scalar && *scalar != Scalar::Ptr) {
        made.value = b.integer(vir::Type::I64, made.printed);
        return true;
    }
    made.value = lowering.expression(made.expression, b);
    if (lowering.failed)
        return false;
    if (!b.is_constant(made.value))
        return refuse("an asm operand that is not a constant address");
    return true;
}

/* a small class or a float in a general register: its bytes */
bool AssemblyLowering::bytes_operand(Operand &made)
{
    Type type = made.expression.type();
    auto layout = lowering.context.layout(type);
    Optional<Scalar> scalar;
    if (layout)
        scalar = integer_of_size(layout->size);
    if (!scalar)
        return refuse("an asm register operand of this type");
    Value object{};
    if (!made.expression.is_prvalue()) {
        object = lowering.address(made.expression, b);
    } else {
        object = lowering.temporary(type, b);
        if (type.as_class()) {
            lowering.initialize_object(made.expression, object, false, b);
            /* [class.temporary]/4: destroyed at the statement's end */
            if (!Lowering::trivially_destructible(type))
                lowering.live.append({.of = type, .at = object});
        } else if (auto held = lowering.scalar_of(type))
            b.store({.address = object,
                     .scalar = *held,
                     .align = layout->alignment},
                    lowering.expression(made.expression, b));
    }
    if (lowering.failed)
        return false;
    made.scalar = *scalar;
    made.place = {.address = object,
                  .scalar = *scalar,
                  .align = layout->alignment,
                  .is_volatile = type.is_volatile()};
    if (!made.output || made.in_out)
        made.value = b.load(made.place);
    made.type = codegen::gen::scalar_type(*scalar);
    return true;
}

/* a vector of 16 bytes in a vector register (of 8 on arm64, whose d
   register is a floating-point one's: its bytes as a double's) */
bool AssemblyLowering::vector_operand(Operand &made)
{
    Type type = made.expression.type();
    ObjectLayout layout = *lowering.context.layout(type);
    bool half = !x64 && layout.size == 8;
    if (made.kind != Kind::VectorRegister || (layout.size != 16 && !half) ||
        is_bool_vector(*type.as_vector()))
        return refuse("an asm register operand of this type");
    made.scalar = Scalar::F64;
    made.type = vir::Type::F64;
    if (!half) {
        made.whole = true;
        made.type = vir::Type::I64x2;
        /* (without SSE2 there is no vector register to use) */
        if (x64 && !lowering.vectors.bytes)
            return refuse("an asm vector register operand without SSE2");
    }
    uint32_t align = layout.alignment;
    Value held{};
    if (made.expression.is_prvalue()) {
        held = lowering.expression(made.expression, b);
    } else {
        held = lowering.address(made.expression, b);
        align = lowering.alignment_of(made.expression, align);
    }
    if (lowering.failed)
        return false;
    made.place = {.address = held,
                  .scalar = Scalar::F64,
                  .align = align,
                  .is_volatile = type.is_volatile()};
    if (type.is_volatile())
        return refuse("a volatile vector asm operand");
    if (!made.output || made.in_out)
        made.value = read_place(made);
    return true;
}

Value AssemblyLowering::read_place(const Operand &o)
{
    if (o.whole)
        return b.load_vector(o.place.address, o.type, o.place.align);
    return b.load(o.place);
}

/* an output's place, an input's value */
bool AssemblyLowering::register_operand(Operand &made)
{
    Type type = made.expression.type();
    if (type.as_vector())
        return vector_operand(made);
    auto scalar = lowering.scalar_of(type);
    bool floating = scalar && codegen::gen::scalar_is_float(*scalar);
    bool in_vector = made.kind == Kind::VectorRegister;
    if (in_vector && !floating)
        return refuse("an asm vector register operand of this type");
    if (!in_vector && (floating || type.as_class()))
        return bytes_operand(made);
    if (!scalar)
        return refuse("an asm register operand of this type");
    if (made.output) {
        made.place = {.address = lowering.address(made.expression, b),
                      .scalar = *scalar,
                      .align = codegen::gen::scalar_size(*scalar),
                      .is_volatile = type.is_volatile()};
        made.field = designated_bit_field(made.expression);
        if (made.in_out && !lowering.failed) {
            if (made.field)
                made.value = lowering.bit_field_value(
                    *made.field, made.place.address, made.place.is_volatile, b);
            else
                made.value = b.load(made.place);
        }
    } else {
        made.value = lowering.expression(made.expression, b);
    }
    made.scalar = *scalar;
    made.type = codegen::gen::scalar_type(*scalar);
    return !lowering.failed;
}

/* the template prints the operand: %N, %[name], each with a modifier letter
   or without */
bool AssemblyLowering::is_printed(uint32_t operand) const
{
    const Context &context = lowering.context;
    OwnedBuffer pool;
    context.characters(assembly.form().text, pool.get());
    CheckedSpan<const char> text(pool.data(), pool.size());
    Name name(0);
    uint32_t next = 0;
    for (AssemblyPart part : assembly.parts())
        if (part.operand && next++ == operand)
            name = part.name;
    for (size_t i = 0; i + 1 < text.size(); i++) {
        if (text[i] != '%')
            continue;
        i++;
        if (i + 1 < text.size() && ((text[i] >= 'a' && text[i] <= 'z') ||
                                    (text[i] >= 'A' && text[i] <= 'Z')))
            i++;
        uint32_t number = 0;
        size_t first = i;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9')
            number = number * 10 + static_cast<uint32_t>(text[i++] - '0');
        if (i != first) {
            i--;
            if (number == operand)
                return true;
            continue;
        }
        if (text[i] != '[' || name == Name(0))
            continue;
        size_t length = 0;
        const char *spelled = context.spelling(name, &length);
        if (i + 1 + length < text.size() && text[i + 1 + length] == ']' &&
            !memcmp(&text[i + 1], spelled, length))
            return true;
    }
    return false;
}

/* a narrower integer input is extended to its output's width, with zeros,
   a signed one's too; of a wider one, the output is the low part of its
   register, which the template cannot name then ([impl.clang]) */
bool AssemblyLowering::matching_value(Operand &made)
{
    Operand &out = operands[*made.tied];
    if (out.type == made.type)
        return true;
    if (out.whole || made.whole || codegen::gen::scalar_is_float(made.scalar) ||
        codegen::gen::scalar_is_float(out.scalar))
        return refuse("a matching asm operand of another type");
    if (codegen::gen::scalar_size(made.scalar) >
        codegen::gen::scalar_size(out.scalar)) {
        if (label_count || is_printed(*made.tied))
            return refuse("an asm input wider than the output it matches");
        out.type = made.type;
        out.in_register = made.scalar;
        return true;
    }
    Scalar from = made.scalar;
    if (codegen::gen::scalar_is_signed(from))
        from = *integer_of_size(codegen::gen::scalar_size(from));
    /* (the bits above a char's or short's width cleared first) */
    made.value = b.convert(made.value, made.scalar, from);
    made.value = b.convert(made.value, from, out.scalar);
    made.scalar = out.scalar;
    made.type = out.type;
    return true;
}

bool AssemblyLowering::evaluate(Operand &made)
{
    switch (made.kind) {
    case Kind::Immediate:
    case Kind::Zero:
        return immediate_operand(made);
    case Kind::Memory:
        /* (its address is in a register) */
        made.value = lowering.address(made.expression, b);
        if (lowering.failed)
            return false;
        if (x64)
            made.value = b.constant_address(made.value);
        if (x64 && lowering.back_end.asm_address_is_direct(
                       b, made.value, (used >> 12 & 1) != 0)) {
            made.reg = no_register;
            return true;
        }
        break;
    default:
        if (!register_operand(made))
            return false;
        break;
    }
    if (made.tied)
        return matching_value(made);
    if (made.kind == Kind::VectorRegister) {
        uint32_t reg = take_vector(made.low);
        if (reg == no_register)
            return refuse("more asm operands than registers");
        /* (VIR_REGISTER_MAKE: a vector) */
        made.reg = 1U << 6 | reg;
        return true;
    }
    if (made.reg != no_register) {
        made.bits = codegen::gen::asm_stand_in_bits(target, made.reg);
        if (!made.bits)
            return true;
        clobbered |= 1U << made.reg;
    }
    made.reg = take();
    if (made.reg == no_register)
        return refuse("more asm operands than registers");
    return true;
}

Value AssemblyLowering::slot_value(const Operand &o)
{
    if (o.whole)
        return b.load_vector(o.slot, o.type, 16);
    return b.load({.address = o.slot, .scalar = o.scalar, .align = 16});
}

/* asm goto: a register output goes through a slot, its register an in-out
   operand and the slot's address another, which the back end stores it to
   on every way out */
bool AssemblyLowering::output_slots()
{
    for (Operand &o : operands) {
        if (!o.is_result())
            continue;
        o.slot = b.slot(16, 16);
        o.slot_reg = take();
        if (o.slot_reg == no_register)
            return refuse("more asm operands than registers");
        if (o.in_out)
            continue;
        /* an input in the same register, tied to the output or put there by
           a letter: what the register holds on entry */
        bool from_input = false;
        for (const Operand &other : operands)
            if (!other.output && other.reg == o.reg &&
                (other.kind == Kind::Register ||
                 other.kind == Kind::VectorRegister)) {
                o.value = other.value;
                from_input = true;
            }
        if (!from_input)
            o.value = slot_value(o);
    }
    return true;
}

void AssemblyLowering::add_word(uint32_t operand, uint32_t reg, Kind kind,
                                uint32_t bits)
{
    words.append(operand | reg << 8 | static_cast<uint32_t>(kind) << 16 | bits);
}

/* the instruction's words (SPEC-vir.md 8.6): the results, then the operands
   read, then what is clobbered */
bool AssemblyLowering::describe()
{
    words.append(0);
    words.append(0);
    uint32_t results = 0, inputs = 0;
    for (uint32_t i = 0; i < operands.size(); i++) {
        const Operand &o = operands[i];
        if (!o.is_result())
            continue;
        if (o.kind == Kind::VectorRegister)
            clobbered_vector |= 1U << VIR_REGISTER_NUMBER(o.reg);
        else
            clobbered |= 1U << o.reg;
        if (label_count)
            continue;
        add_word(i, o.reg, o.kind, o.bits);
        results++;
        result_type = o.type;
    }
    for (uint32_t i = 0; i < operands.size(); i++) {
        const Operand &o = operands[i];
        if (o.is_result() && !o.in_out && !label_count)
            continue;
        uint32_t bits = o.bits;
        if (o.is_result())
            bits |= in_out_bit;
        add_word(i, o.reg, o.kind, bits);
        words.append(o.value.id);
        inputs++;
        if (o.is_result() && label_count) {
            add_word(i, o.slot_reg, Kind::OutputSlot, 0);
            words.append(o.slot.id);
            inputs++;
        }
    }
    if (inputs > VIR_REGISTER_CONSTRAINT_MAX)
        return refuse("more asm inputs than the allocator takes");
    words[0] = results;
    words[1] = inputs;
    /* (arm64's x19-x28 in an operand: the prologue saves them) */
    if (!x64)
        clobbered |= used & 0x1ff80000U;
    words.append(clobbered);
    words.append(clobbered_vector);
    if (results > 1)
        result_type = vir::Type::Multi;
    return true;
}

void AssemblyLowering::write(const Operand &o, Value value)
{
    if (o.field)
        lowering.store_bit_field(*o.field, o.place.address, value,
                                 o.place.is_volatile, b);
    else if (o.whole)
        b.store_vector(o.place.address, value, o.place.align);
    else
        b.store(o.place, value);
}

void AssemblyLowering::write_results(Value made)
{
    OwnedArray<Value> values;
    for (const Operand &o : operands) {
        if (!o.is_result())
            continue;
        Value value = made;
        if (result_type == vir::Type::Multi)
            value = b.asm_result(made, o.type, values.size());
        if (o.in_register)
            value = b.convert(value, *o.in_register, o.scalar);
        values.append(value);
    }
    uint32_t next = 0;
    for (const Operand &o : operands)
        if (o.is_result())
            write(o, values[next++]);
}

void AssemblyLowering::write_slots()
{
    for (const Operand &o : operands)
        if (o.is_result())
            write(o, slot_value(o));
}

/* asm goto: a way out to each label, and past the statement */
void AssemblyLowering::jump(uint32_t statement)
{
    OwnedArray<codegen::gen::Label> targets;
    for (uint32_t i = 0; i <= label_count; i++)
        targets.append(b.label());
    b.inline_assembly_goto(statement, words.data(), words.size(),
                           targets.data(), label_count + 1);
    uint32_t next = 1;
    for (AssemblyPart part : assembly.parts()) {
        if (!part.label)
            continue;
        b.place_alone(targets[next++]);
        write_slots();
        lowering.goto_label(*part.label, b);
    }
    b.place_alone(targets[0]);
    write_slots();
}

void AssemblyLowering::statement()
{
    uint32_t number = record();
    for (AssemblyPart part : assembly.parts())
        if (part.kind == AssemblyPartKind::Clobber && !clobber(part))
            return;
    used = clobbered;
    /* (v8-v15 are callee-saved, xmm14 and xmm15 the lowering's) */
    used_vector = clobbered_vector | 0xff00U;
    if (x64)
        used_vector = clobbered_vector | 0xc000U;
    for (AssemblyPart part : assembly.parts())
        if (part.operand && !constrain(part))
            return;
    uint32_t mark = lowering.live.size();
    for (Operand &made : operands)
        if (!evaluate(made))
            return;
    for (Operand &made : operands)
        if (made.tied) {
            made.reg = operands[*made.tied].reg;
            made.bits = operands[*made.tied].bits;
        }
    if (label_count && !output_slots())
        return;
    if (!describe())
        return;
    if (label_count)
        jump(number);
    else
        write_results(
            b.inline_assembly(number, words.data(), words.size(), result_type));
    lowering.end_full_expression(mark, b);
}

} // namespace cplusplus::sema2
