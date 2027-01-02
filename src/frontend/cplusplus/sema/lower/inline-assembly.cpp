/*
 * inline-assembly.cpp: [ext:gnu_asm_statements] (GCC manual 6.47) operands in a
 * general or vector register, in memory or a constant, and asm goto.  The
 * registers are fixed here, so that no operand's choice is left to the
 * register allocator.  What a constraint asks for beyond that is refused.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::FunctionBuilder;
using codegen::gen::is_half;
using codegen::gen::Scalar;
using codegen::gen::Value;

AssemblyLowering::AssemblyLowering(Lowering &lowering, FunctionBuilder &b,
                                   Statement written)
    : lowering(lowering), b(b), target(lowering.back_end.target()),
      x64(target == vir::Target::X8664linux), at(written.where()),
      assembly(written.assembly())
{
    lowering.debug.reported_at(at, b);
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
    std::array<char, 8> numbered{};
    const char *spelled =
        frontend::assembly_register_spelling(x64, name.data(), numbered);
    if (!codegen::gen::asm_clobber(target, spelled, general_file.clobbered,
                                   vector_file.clobbered))
        return refuse("an asm clobber of this register");
    return true;
}

bool AssemblyLowering::in_one_register(const Operand &operand)
{
    auto layout = lowering.context.layout(operand.expression.type());
    return layout && layout->size <= 8;
}

/* whether register_operand has the operand in a general register: an integer
   or a pointer, or another value of a register's size */
bool AssemblyLowering::fits_general_register(const Operand &operand)
{
    Type type = operand.expression.type();
    auto scalar = lowering.scalar_of(type);
    if (scalar && !codegen::gen::scalar_is_float(*scalar))
        return true;
    auto layout = lowering.context.layout(type);
    return !layout || integer_of_size(layout->size);
}

/* the output of this name, by its number */
Optional<uint32_t> AssemblyLowering::output_named(const char *name,
                                                  size_t length) const
{
    uint32_t number = 0;
    for (AssemblyPart part : assembly.parts()) {
        if (part.kind != AssemblyPartKind::Output)
            continue;
        if (!(part.name == Name(0))) {
            size_t spelled_length = 0;
            const char *spelled =
                lowering.context.spelling(part.name, &spelled_length);
            if (spelled_length == length && !memcmp(spelled, name, length))
                return number;
        }
        number++;
    }
    return none_value;
}

/* [impl.clang] "X", any operand: the place clang gives a value of its type */
void AssemblyLowering::any_class(const Operand &made, Classes &classes)
{
    Type type = made.expression.type();
    auto scalar = lowering.scalar_of(type);
    auto layout = lowering.context.layout(type);
    const bool floating = scalar && codegen::gen::scalar_is_float(*scalar);
    const uint64_t size = layout->size;
    if (floating || type.as_vector()) {
        if (!x64 || (floating && size <= 8) || (!floating && size == 16))
            classes.in_vector = true;
        else
            classes.in_memory = true;
        return;
    }
    if (!scalar || size > 8) {
        classes.in_memory = true;
        return;
    }
    if (!made.output && lowering.designates_function(made.expression)) {
        classes.immediate = true;
        return;
    }
    classes.in_register = true;
    classes.immediate = !made.output && *scalar != Scalar::Ptr;
}

/* the letters of `constraint`, after an output's = or + */
bool AssemblyLowering::constraint_classes(const char *constraint, Operand &made,
                                          Classes &classes)
{
    const char *registers = "rpg", *memory = "mQog", *vectors = "wxy";
    const char *immediates = "iInJKLMNsgS";
    if (x64) {
        registers = "rqRQgp";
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
        } else if (one_of("%?!*", *c)) {
            /* (commutative, and hints for the choice between alternatives) */
        } else if (*c == '#') {
            c += strcspn(c, ",") - 1;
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
        } else if (made.output && !strncmp(c, "@cc", 3)) {
            /* the condition into a register (the back end's setcc, cset) */
            classes.in_register = true;
            break;
        } else if (*c == 'X') {
            any_class(made, classes);
        } else if (!made.output && *c == '[') {
            made.tied = output_named(c + 1, strcspn(c + 1, "]"));
            if (!made.tied)
                return refuse("a matching asm constraint of this form");
            c += strcspn(c, "]");
        } else if (x64 && c[0] == 'W' && c[1] == 's') {
            /* a symbol's address (+ offset), printed without a '$' */
            classes.immediate = true;
            c++;
        } else if (!x64 && c[0] == 'U' && c[1] == 'p') {
            return refuse("a predicate register asm operand");
        } else if (!x64 && c[0] == 'U' && c[1] == 'c') {
            /* one of w8-w11 or of w12-w15 */
            classes.in_register = true;
            made.first = 8;
            if (c[2] == 'j')
                made.first = 12;
            c += 2;
        } else if (x64 && c[0] == 'Y' && c[1] == 'z') {
            classes.in_vector = true;
            classes.fixed = 0;
            c++;
        } else if (x64 && c[0] == 'Y' && one_of("it2", c[1])) {
            classes.in_vector = true;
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
        /* (what must be a constant: of a constexpr function's call too) */
        if (!held && !classes.in_register && classes.immediate)
            held = lowering.initializer_constant(made.expression);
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
    if (scalar && !codegen::gen::scalar_is_float(*scalar)) {
        made.kind = Kind::Immediate;
        made.bits = codegen::gen::asm_open_bits(*scalar);
        made.open = codegen::gen::asm_open_scalar(target, constraint, *scalar);
        return true;
    }
    return refuse("an asm immediate that is not an integer constant");
}

bool AssemblyLowering::fix_register(uint32_t reg, Operand &made,
                                    RegisterFile &file)
{
    made.reg = reg;
    uint32_t bit = 1U << reg;
    bool is_read = !made.output || made.in_out || made.early;
    if ((file.clobbered & bit) || (made.output && (file.written & bit)) ||
        (is_read && (file.read & bit)))
        return refuse("two asm operands in one register");
    if (made.output)
        file.written |= bit;
    if (is_read)
        file.read |= bit;
    file.used |= bit;
    return true;
}

/* [ext:gnu_asm_labels] (GCC manual 6.48.5.2): an operand that is a local
   register variable is in its register, whichever file of registers its
   constraint asks for ([impl.clang]) */
bool AssemblyLowering::variable_register(Operand &made, Classes &classes)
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
    size_t length = 0;
    const char *written = lowering.context.spelling(*label, &length);
    OwnedBuffer name;
    common::buffer_append(name.get(), written, length);
    common::buffer_append(name.get(), "", 1);
    std::array<char, 8> numbered{};
    const char *spelled =
        frontend::assembly_register_spelling(x64, name.data(), numbered);
    if (auto vector = codegen::gen::asm_vector_register(target, spelled)) {
        made.kind = Kind::VectorRegister;
        classes.fixed = *vector;
        return true;
    }
    auto number = lowering.context.general_register(spelled);
    if (!number)
        return refuse("a register variable not in a general register");
    if (classes.fixed && *classes.fixed != *number &&
        made.kind == Kind::Register)
        return refuse("a register variable under a constraint of another "
                      "register");
    made.kind = Kind::Register;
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
    /* [impl.clang]: a value no register holds takes the memory of "r,m", "rm"
       and "g" */
    if (classes.in_memory && !fits_general_register(made)) {
        classes.in_register = false;
        classes.immediate = false;
    }
    if (made.tied) {
        if (!matching_kind(made))
            return false;
    } else if (classes.in_vector && !classes.in_register) {
        made.kind = Kind::VectorRegister;
    } else if (!made.output && classes.immediate) {
        /* (what is a constant of any operand's is one of "i") */
        if (strchr(constraint, 'X'))
            constraint = "i";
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
        !fix_register(*classes.fixed, made, general_file))
        return false;
    if (classes.fixed && made.kind == Kind::VectorRegister &&
        !fix_register(*classes.fixed, made, vector_file))
        return false;
    operands.append(made);
    return true;
}

/* a general register no operand has and the asm does not clobber, in the
   order the C front end's lowering takes them; one of the four from `first`
   up when it is given */
uint32_t AssemblyLowering::take(uint32_t first)
{
    if (first) {
        for (uint32_t reg = first; reg < first + 4; reg++)
            if (!(general_file.used & (1U << reg))) {
                general_file.used |= 1U << reg;
                return reg;
            }
        return no_register;
    }
    if (x64) {
        static constexpr std::array<uint8_t, 11> order = {0, 1, 2,  6,  7, 8,
                                                          9, 3, 13, 14, 15};
        for (uint8_t reg : order)
            if (!(general_file.used & (1U << reg))) {
                general_file.used |= 1U << reg;
                return reg;
            }
        return no_register;
    }
    for (uint32_t reg = 0; reg < 29; reg++) {
        /* (x16-x18: the linker's, the lowering's and the platform's) */
        if (reg >= 16 && reg <= 18)
            continue;
        if (!(general_file.used & (1U << reg))) {
            general_file.used |= 1U << reg;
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
        if ((!low || reg < 8) && !(vector_file.used & (1U << reg))) {
            vector_file.used |= 1U << reg;
            return reg;
        }
    }
    return no_register;
}

/* a constant's number, or an address constant's symbol */
bool AssemblyLowering::immediate_operand(Operand &made)
{
    auto scalar = lowering.scalar_of(made.expression.type());
    if (made.open) {
        Value value = lowering.expression(made.expression, b);
        value = b.convert(value, *scalar, *made.open);
        made.value = b.convert(value, *made.open, Scalar::I64);
        return !lowering.failed;
    }
    if (scalar && *scalar != Scalar::Ptr) {
        made.value = b.integer(vir::Type::I64, made.printed);
        return true;
    }
    made.value = lowering.expression(made.expression, b);
    if (lowering.failed)
        return false;
    uint64_t number = 0;
    if (b.constant_bits(made.value, number)) {
        made.value = b.integer(vir::Type::I64, static_cast<int64_t>(number));
        return true;
    }
    made.value = b.constant_address(made.value);
    if (!b.is_constant(made.value))
        made.bits = codegen::gen::asm_open_bits(Scalar::Ptr);
    return true;
}

/* the address of a temporary that holds prvalue `expression` */
Value AssemblyLowering::value_in_memory(Expression expression)
{
    Type type = expression.type();
    Value object = lowering.temporary(type, b);
    if (auto held = lowering.scalar_of(type)) {
        b.store({.address = object,
                 .scalar = *held,
                 .align = lowering.context.layout(type)->alignment},
                lowering.expression(expression, b));
        return object;
    }
    lowering.initialize_object(expression, object, false, b);
    /* [class.temporary]/4: destroyed at the statement's end */
    if (type.as_class() && !Lowering::trivially_destructible(type))
        lowering.live.append({.of = type, .at = object});
    return object;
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
        object = value_in_memory(made.expression);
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
   register is a floating-point one's: its bytes as a double's; there too an
   __int128, a long double or a class of 16 bytes) */
bool AssemblyLowering::vector_operand(Operand &made)
{
    Type type = made.expression.type();
    ObjectLayout layout = *lowering.context.layout(type);
    bool half = !x64 && layout.size == 8;
    auto of_lanes = type.as_vector();
    if (made.kind != Kind::VectorRegister || (layout.size != 16 && !half) ||
        (of_lanes && is_bool_vector(*of_lanes)))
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
    auto scalar = lowering.scalar_of(type);
    if (!of_lanes && made.expression.kind() == ExpressionKind::LvalueToRvalue) {
        held = lowering.address(made.expression.operand(), b);
        align = lowering.alignment_of(made.expression.operand(), align);
    } else if (made.expression.is_prvalue() && !of_lanes && scalar) {
        held = b.slot(16, 16);
        b.store({.address = held, .scalar = *scalar, .align = 16},
                lowering.expression(made.expression, b));
        align = 16;
    } else if (made.expression.is_prvalue() && !of_lanes) {
        return refuse("an asm vector register operand of this type");
    } else if (made.expression.is_prvalue()) {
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
    auto layout = lowering.context.layout(type);
    if (in_vector && !x64 && layout && layout->size == 16)
        return vector_operand(made);
    if (type.as_class() || is_half(lowering.wide_kind(type)) ||
        (!in_vector && floating))
        return bytes_operand(made) && (!in_vector || vector_bits(made));
    if (!scalar || (in_vector && !floating && layout->size > 8))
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
    if (lowering.failed)
        return false;
    return !in_vector || floating || vector_bits(made);
}

/* an integer's, a pointer's, a half's or a class's bits, in a general register so far,
   in a vector register: there they are a floating-point value's (on x86-64
   of 4 or 8 bytes, as [impl.clang]) */
bool AssemblyLowering::vector_bits(Operand &made)
{
    const uint32_t size = codegen::gen::scalar_size(made.scalar);
    if (x64 && size < 4)
        return refuse("an asm vector register operand of this type");
    made.bits_of_integer = true;
    made.type = vir::Type::F32;
    if (size == 8)
        made.type = vir::Type::F64;
    if (!made.output || made.in_out)
        made.value = to_vector(made, made.value);
    return true;
}

Value AssemblyLowering::to_vector(const Operand &o, Value value)
{
    if (o.scalar == Scalar::Ptr)
        value = b.convert(value, Scalar::Ptr, Scalar::U64);
    return b.bitcast(value, o.type);
}

Value AssemblyLowering::from_vector(const Operand &o, Value value)
{
    if (o.type == vir::Type::F32)
        return b.bitcast(value, vir::Type::I32);
    value = b.bitcast(value, vir::Type::I64);
    if (o.scalar == Scalar::Ptr)
        value = b.convert(value, Scalar::U64, Scalar::Ptr);
    return value;
}

/* the template prints the operand: %N, %[name], each with a modifier letter
   or without */
bool AssemblyLowering::is_printed(uint32_t operand) const
{
    const Context &context = lowering.context;
    OwnedBuffer pool;
    context.characters(assembly.form().text, pool.get());
    common::buffer_append(pool.get(), "", 1);
    CheckedSpan<const char> spelled;
    uint32_t next = 0;
    for (AssemblyPart part : assembly.parts())
        if (part.operand && next++ == operand && !(part.name == Name(0))) {
            size_t length = 0;
            const char *name = context.spelling(part.name, &length);
            spelled = {name, length};
        }
    const char *text = pool.data();
    frontend::AssemblyReference reference;
    while (frontend::assembly_reference_next(text, reference)) {
        if (!reference.name && reference.number == operand)
            return true;
        if (reference.length && reference.length == spelled.size() &&
            !memcmp(reference.name, spelled.data(), spelled.size()))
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
    if (out.whole || made.whole || out.bits_of_integer ||
        made.bits_of_integer || codegen::gen::scalar_is_float(made.scalar) ||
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
        if (made.expression.is_prvalue()) /* ("X" of a class or __int128) */
            made.value = value_in_memory(made.expression);
        else
            made.value = lowering.address(made.expression, b);
        if (lowering.failed)
            return false;
        if (x64)
            made.value = b.constant_address(made.value);
        if (x64 && lowering.back_end.asm_address_is_direct(
                       b, made.value, (general_file.used >> 12 & 1) != 0)) {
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
        if (made.reg != no_register) {
            made.bits =
                codegen::gen::asm_vector_stand_in_bits(target, made.reg);
            vector_file.clobbered |= 1U << made.reg;
            if (!made.bits) {
                made.reg |= 1U << 6;
                return true;
            }
        }
        uint32_t reg = take_vector(made.low);
        if (reg == no_register)
            return refuse("more asm operands than registers");
        /* (vir::register_make: a vector) */
        made.reg = 1U << 6 | reg;
        return true;
    }
    if (made.reg != no_register) {
        made.bits = codegen::gen::asm_stand_in_bits(target, made.reg);
        if (!made.bits)
            return true;
        general_file.clobbered |= 1U << made.reg;
    }
    made.reg = take(made.first);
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
        o.slot_reg = take(0);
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
        if (from_input)
            continue;
        o.value = slot_value(o);
        if (o.bits_of_integer)
            o.value = to_vector(o, o.value);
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
            vector_file.clobbered |= 1U << vir::register_number(o.reg);
        else
            general_file.clobbered |= 1U << o.reg;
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
    if (inputs > vir::REGISTER_CONSTRAINT_MAX)
        return refuse("more asm inputs than the allocator takes");
    words[0] = results;
    words[1] = inputs;
    /* (arm64's x19-x28 in an operand: the prologue saves them) */
    if (!x64)
        general_file.clobbered |= general_file.used & 0x1ff80000U;
    words.append(general_file.clobbered);
    words.append(vector_file.clobbered);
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
    /* (every result right behind the asm, before what is made of one) */
    OwnedArray<Value> values;
    for (const Operand &o : operands) {
        if (!o.is_result())
            continue;
        Value value = made;
        if (result_type == vir::Type::Multi)
            value = b.asm_result(made, o.type, values.size());
        values.append(value);
    }
    uint32_t next = 0;
    for (const Operand &o : operands) {
        if (!o.is_result())
            continue;
        Value &value = values[next++];
        if (o.bits_of_integer)
            value = from_vector(o, value);
        if (o.in_register)
            value = b.convert(value, *o.in_register, o.scalar);
    }
    next = 0;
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
    general_file.used = general_file.clobbered;
    /* (v8-v15 are callee-saved, xmm14 and xmm15 the lowering's) */
    vector_file.used = vector_file.clobbered | 0xff00U;
    if (x64)
        vector_file.used = vector_file.clobbered | 0xc000U;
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

} // namespace cplusplus::sema

} // extern "C++"
