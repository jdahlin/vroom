/* inline-asm: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

/* [ext:gnu_asm_statements] the conditions of a flag output "=@cc<cond>"
   (GCC manual 6.48.2.4): the x86 condition codes, each with its negations */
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

/* an input's value in a register or an immediate constraint's constant */
bool Emitter::asm_constant(SemanticIndex index, int64_t &out) const
{
    const SemanticNode &n = node(index);
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s) || s == Scalar::Ptr ||
        ::codegen::gen::scalar_is_float(s))
        return false;
    if (n.category == ValueCategory::Prvalue) {
        out = static_cast<int64_t>(n.value);
        return n.evaluation == Constness::Constant;
    }
    if (n.kind != SemanticNode::Kind::Entity)
        return false;
    const Entity &v = a.entity_table[n.declared_a()];
    /* (a reference's entity keeps no value of the object it is bound to) */
    QualifiedType referee;
    if (v.kind != Entity::Kind::Variable || v.usable != Constness::Constant ||
        referee_of(v.type, referee))
        return false;
    out = static_cast<int64_t>(v.value);
    return true;
}

/* a pointer constant: the address of an object or function with static
   storage, [expr.const]/13 ("Ws", "i" of an address) */
bool Emitter::asm_address_constant(SemanticIndex index) const
{
    const SemanticNode &n = node(index);
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s) || s != Scalar::Ptr)
        return false;
    if (n.category == ValueCategory::Prvalue)
        return true;
    if (n.kind != SemanticNode::Kind::Entity)
        return false;
    const Entity &v = a.entity_table[n.entity_a()];
    return v.kind == Entity::Kind::Variable && v.constexpr_ && v.definition &&
           node(v.definition).category == ValueCategory::Prvalue;
}

/* the type of operand o in a general or vector register, and where it is
   (an output) or its value */
bool Emitter::asm_register_operand(SemanticIndex index, AsmOperand &made)
{
    QualifiedType t = node(index).type;
    bool glvalue = node(index).category != ValueCategory::Prvalue;
    bool in_vector = made.kind == AsmKind::VectorRegister;
    bool read = !made.output || made.in_out;
    Scalar s = Scalar::I64;
    if (vector(t)) {
        if (!in_vector || a.size_of_type(t) != 16 ||
            !scalar_of(record(t).operand, s))
            return refuse("an asm register operand of this type");
        made.whole = true;
        made.type = asm_lanes(s);
        Address x;
        if (glvalue) {
            if (!address_of(index, x))
                return false;
        } else if (!vector_operand(index, x)) {
            return false;
        }
        made.place = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
        if (read)
            made.value = b->load_vector(x.at, made.type, x.align);
        return true;
    }
    uint64_t size = a.size_of_type(t);
    bool bytes = record(t).kind == Type::Kind::ClassType;
    bool floating =
        !bytes && scalar_of(t, s) && ::codegen::gen::scalar_is_float(s);
    if (in_vector && !floating)
        return refuse("an asm vector register operand of this type");
    if (!in_vector && (bytes || floating)) {
        /* (a small class or a float in a general register: its bytes) */
        Address x;
        if (size == 1)
            s = Scalar::U8;
        else if (size == 2)
            s = Scalar::U16;
        else if (size == 4)
            s = Scalar::U32;
        else if (size == 8)
            s = Scalar::U64;
        else
            return refuse("an asm register operand of this type");
        if (glvalue) {
            if (!address_of(index, x))
                return false;
        } else if (!materialize(index, x)) {
            return false;
        }
        made.place = {.address = x.at, .scalar = s, .align = x.align};
        if (read)
            made.value = b->load(made.place);
    } else {
        if (!scalar_of(t, s))
            return refuse("an asm register operand of this type");
        int64_t constant_value = 0;
        if (made.output) {
            if (!place(index, made.place))
                return false;
            if (made.in_out)
                made.value = b->load(made.place);
        } else if (glvalue && asm_constant(index, constant_value)) {
            made.value = constant(s, static_cast<uint64_t>(constant_value));
        } else if (glvalue) {
            Place from;
            if (!place(index, from))
                return false;
            made.value = b->load(from);
        } else {
            made.value = value(index);
        }
        if (read && !made.value)
            return false;
    }
    made.scalar = s;
    made.type = ::codegen::gen::scalar_type(s);
    return true;
}

/* [ext:gnu_asm_statements] operands in a general or vector register, in
   memory or a constant, and asm goto: the registers are fixed here, as
   codegen/vir/lower-asm.cpp does for C.  Anything else is refused. */
bool Emitter::asm_statement(const SemanticNode &n)
{
    auto assembled = n.as<SemanticNode::Kind::GnuAsmStatement>();
    uint32_t statement = 0;
    if (!r.unit.asm_statement(n, &statement))
        return refuse("an asm statement without a record");
    auto label_count = assembled.flags() >> 8;
    if (label_count && !jump_allowed())
        return false;
    bool x64 = r.target == vir::Target::X8664linux;
    std::array<char, 32> text = {};
    uint32_t clobbered = 0, clobbered_vector = 0;
    CheckedSpan<const uint32_t> clobbers =
        a.semantics.items(assembled.clobbers_first());
    for (uint32_t i = 0; i < assembled.clobbers_count(); i++) {
        if (!asm_string(TokenIndex{clobbers[i]}, text.data(), text.size()) ||
            !::codegen::gen::asm_clobber(r.target, text.data(), clobbered,
                                         clobbered_vector))
            return refuse("an asm clobber of this register");
        /* (an asm here has no unwind edge) */
        if (r.exceptions && !strcmp(text.data(), "unwind"))
            return refuse("an asm that may unwind");
    }
    NodeList items = a.semantics.nodes(assembled.operands_first());
    OwnedArray<AsmOperand> operands;
    /* the registers the operands take, in lower-asm.cpp's order */
    static constexpr std::array<uint8_t, 11> x64_order = {0, 1, 2,  6,  7, 8,
                                                          9, 3, 13, 14, 15};
    static constexpr std::array<uint8_t, 23> vector_order = {
        16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27,
        28, 29, 30, 0,  1,  2,  3,  4,  5,  6,  7};
    uint32_t used = clobbered;
    /* (v8-v15 are callee-saved, xmm14 and xmm15 the lowering's) */
    uint32_t used_vector = clobbered_vector | 0xff00U;
    if (x64)
        used_vector = clobbered_vector | 0xc000U;
    /* an input may be in the register of an output written at the end (no
       & or +): the registers taken as outputs and as inputs */
    uint32_t written = 0, read = 0;
    const char *registers = "rpg", *memory = "mQog", *vectors = "wxy";
    const char *immediates = "iInJKLMNsg";
    if (x64) {
        registers = "rqRQg";
        memory = "mogV";
        vectors = "xv";
        immediates = "inIJKLMNOeZsg";
    }
    bool with_alternatives = false;
    /* the fixed registers first: no other operand takes theirs */
    for (uint32_t i = 0; i < assembled.operands_count(); i++) {
        const SemanticNode &o = node(items[i]);
        if (!asm_string(o.at, text.data(), text.size()))
            return refuse("an asm constraint of this form");
        const char *c = text.data();
        AsmOperand made;
        made.output = o.as<SemanticNode::Kind::GnuAsmOperand>().output() != 0;
        bool early = false;
        if (made.output) {
            made.in_out = *c == '+';
            c++;
        }
        bool in_register = false, in_memory = false, in_vector = false;
        bool immediate = false;
        bool alternatives = false;
        int fixed = -1;
        for (; *c; c++) {
            if (*c == '&') {
                early = true;
            } else if (*c == '%' || *c == ',') {
                /* [ext:gnu_asm_statements] '%': commutative; ',' separates alternatives
                   ("r,m"): the operand may take any of them, as the union
                   of their classes ("rm") where no other operand's
                   alternative depends on its choice */
                if (*c == ',')
                    alternatives = true;
                continue;
            } else if (*c >= '0' && *c <= '9' && !made.output) {
                made.tied = made.tied * (made.tied > 0) * 10 + (*c - '0');
            } else if (!x64 && c[0] == 'U' && c[1] == 'm' && c[2]) {
                in_memory = true;
                c += 2;
            } else if (x64 && strchr("abcdSD", *c)) {
                static constexpr std::array<uint8_t, 6> numbers = {0, 3, 1,
                                                                   2, 6, 7};
                fixed = numbers[static_cast<size_t>(strchr("abcdSD", *c) -
                                                    "abcdSD")];
                in_register = true;
            } else if (x64 && made.output && !strncmp(c, "@cc", 3) &&
                       flag_condition(c + 3)) {
                /* [ext:gnu_asm_statements] a flag output "=@cc<condition>":
                   the condition into a register (the lowering's setcc) */
                if (label_count)
                    return refuse("a flag output of asm goto");
                in_register = true;
                c += strlen(c) - 1;
            } else if (x64 && c[0] == 'W' && c[1] == 's') {
                /* [ext:gnu_asm_statements] x86's "Ws": a symbol's address
                   (+ offset), printed without a '$' */
                immediate = true;
                c++;
            } else if (!x64 && *c == 'Z') {
                immediate = true;
            } else if (strchr(registers, *c) || strchr(memory, *c) ||
                       strchr(vectors, *c) || strchr(immediates, *c)) {
                in_register = in_register || strchr(registers, *c);
                in_memory = in_memory || strchr(memory, *c);
                immediate = immediate || strchr(immediates, *c);
                if (strchr(vectors, *c)) {
                    in_vector = true;
                    made.low = !x64 && *c != 'w';
                }
            } else {
                return refuse("an asm constraint of this form");
            }
        }
        /* alternatives are chosen together across the operands (GCC picks
           one column of all the constraints): a union of classes per operand
           can pair "r" with "m" where no column does, so only one operand
           may have alternatives and none may be tied */
        if (alternatives) {
            if (made.tied >= 0 || with_alternatives)
                return refuse("asm alternatives that depend on each other");
            with_alternatives = true;
        }
        int64_t held = 0;
        if (made.tied >= 0) {
            if (static_cast<uint32_t>(made.tied) >= operands.size() ||
                !operands[static_cast<uint32_t>(made.tied)].output ||
                operands[static_cast<uint32_t>(made.tied)].in_out)
                return refuse("a matching asm constraint of this form");
            made.kind = operands[static_cast<uint32_t>(made.tied)].kind;
            if (made.kind != AsmKind::Register &&
                made.kind != AsmKind::VectorRegister)
                return refuse("a matching asm constraint of this form");
        } else if (in_vector && !in_register) {
            made.kind = AsmKind::VectorRegister;
        } else if (!made.output && immediate &&
                   asm_constant(
                       o.as<SemanticNode::Kind::GnuAsmOperand>().expression(),
                       held)) {
            const char *letters = text.data();
            while (*letters && !::codegen::gen::asm_immediate_letter(
                                   r.target, *letters, held))
                letters++;
            if (!x64 && !held && strchr(text.data(), 'Z'))
                made.kind = AsmKind::Zero;
            else if (*letters)
                made.kind = AsmKind::Immediate;
            else if (!in_register)
                return refuse("an asm immediate out of its constraint's "
                              "range");
        } else if (!made.output && immediate && !in_register &&
                   asm_address_constant(
                       o.as<SemanticNode::Kind::GnuAsmOperand>()
                           .expression())) {
            made.kind = AsmKind::Immediate;
        } else if (in_memory && !in_register) {
            made.kind = AsmKind::Memory;
        } else if (!in_register) {
            return refuse("an asm immediate that is not an integer constant");
        }
        /* (the trampoline's stores name general registers on x86-64) */
        if (x64 && label_count && made.output &&
            made.kind == AsmKind::VectorRegister)
            return refuse("a vector output of asm goto");
        /* [ext:gnu_asm_labels] an operand that is a local register
           variable is in its register (GCC manual 6.48.5.2) */
        if (made.kind == AsmKind::Register) {
            SemanticIndex v =
                o.as<SemanticNode::Kind::GnuAsmOperand>().expression();
            if (node(v).kind == SemanticNode::Kind::Conversion &&
                node(v).conversion() == ConversionKind::LvalueToRvalue)
                v = node(v).as<SemanticNode::Kind::Conversion>().operand();
            if (node(v).kind == SemanticNode::Kind::Entity &&
                a.entity_table[node(v).declared_a()].automatic &&
                a.entity_table[node(v).declared_a()].details().asm_label) {
                OwnedBuffer spelled;
                a.token_spelling(
                    a.entity_table[node(v).declared_a()].details().asm_label,
                    spelled.get());
                int number = gnu_register_variable_number(
                    x64, spelled.data() + 1, spelled.size() - 2);
                if (number < 0)
                    return refuse("a register variable not in a general "
                                  "register");
                if (fixed >= 0 && fixed != number)
                    return refuse("a register variable under a constraint "
                                  "of another register");
                fixed = number;
            }
        }
        if (fixed >= 0 && made.kind == AsmKind::Register) {
            made.reg = static_cast<uint32_t>(fixed);
            uint32_t bit = 1U << made.reg;
            bool is_read = !made.output || made.in_out || early;
            if ((clobbered & bit) || (made.output && (written & bit)) ||
                (is_read && (read & bit)))
                return refuse("two asm operands in one register");
            if (made.output)
                written |= bit;
            if (is_read)
                read |= bit;
            used |= bit;
        }
        operands.append(made);
    }
    auto take = [&]() -> uint32_t {
        if (x64) {
            for (uint8_t reg : x64_order)
                if (!(used & (1U << reg))) {
                    used |= 1U << reg;
                    return reg;
                }
        } else {
            for (uint32_t reg = 0; reg < 29; reg++)
                if ((reg < 16 || reg > 18) && !(used & (1U << reg))) {
                    used |= 1U << reg;
                    return reg;
                }
        }
        return no_register;
    };
    auto take_vector = [&](bool low) -> uint32_t {
        for (uint32_t i = 0; i < 32; i++) {
            uint32_t reg = i;
            if (!x64 && i >= vector_order.size())
                break;
            if (!x64)
                reg = vector_order[i];
            if (x64 && i >= 14)
                break;
            if ((!low || reg < 8) && !(used_vector & (1U << reg))) {
                used_vector |= 1U << reg;
                return reg;
            }
        }
        return no_register;
    };
    FullExpression whole(*this);
    for (uint32_t i = 0; i < assembled.operands_count(); i++) {
        const SemanticNode &o = node(items[i]);
        AsmOperand &made = operands[i];
        if (made.kind == AsmKind::Immediate || made.kind == AsmKind::Zero) {
            int64_t held = 0;
            if (asm_constant(
                    o.as<SemanticNode::Kind::GnuAsmOperand>().expression(),
                    held)) {
                made.value = word(static_cast<uint64_t>(held));
            } else {
                /* an address constant: the symbol's address */
                SemanticIndex expr =
                    o.as<SemanticNode::Kind::GnuAsmOperand>().expression();
                if (node(expr).category != ValueCategory::Prvalue &&
                    node(expr).kind == SemanticNode::Kind::Entity) {
                    const Entity &v = a.entity_table[node(expr).entity_a()];
                    if (v.kind == Entity::Kind::Variable && v.constexpr_ &&
                        v.definition &&
                        node(v.definition).category == ValueCategory::Prvalue)
                        expr = v.definition;
                }
                made.value = value(expr);
                if (!made.value || !b->is_constant(made.value))
                    return refuse("an asm operand that is not a constant "
                                  "address");
            }
            continue;
        }
        if (made.kind == AsmKind::Memory) {
            Address x;
            if (node(o.as<SemanticNode::Kind::GnuAsmOperand>().expression())
                        .category == ValueCategory::Prvalue ||
                !address_of(
                    o.as<SemanticNode::Kind::GnuAsmOperand>().expression(), x))
                return refuse("an asm memory operand that is not an lvalue");
            made.value = x.at;
        } else {
            if (!asm_register_operand(
                    o.as<SemanticNode::Kind::GnuAsmOperand>().expression(),
                    made))
                return false;
            if (made.tied >= 0) {
                const AsmOperand &out =
                    operands[static_cast<uint32_t>(made.tied)];
                if (out.type != made.type) {
                    /* (a narrower integer input is extended to its
                       output's width, as clang does: with zeros) */
                    if (made.in_out || !made.value ||
                        ::codegen::gen::scalar_is_float(made.scalar) ||
                        ::codegen::gen::scalar_is_float(out.scalar) ||
                        ::codegen::gen::scalar_size(made.scalar) >
                            ::codegen::gen::scalar_size(out.scalar))
                        return refuse("a matching asm operand of another type");
                    /* (zero-extended, a signed input's too) */
                    ::codegen::gen::Scalar from = made.scalar;
                    if (::codegen::gen::scalar_is_signed(from))
                        from = static_cast<::codegen::gen::Scalar>(
                            static_cast<uint8_t>(from) + 1);
                    /* (the bits above a char's or short's width cleared
                       first) */
                    made.value = b->convert(made.value, made.scalar, from);
                    made.value = b->convert(made.value, from, out.scalar);
                    made.scalar = out.scalar;
                    made.type = out.type;
                }
                continue;
            }
        }
        if (made.kind == AsmKind::VectorRegister) {
            uint32_t reg = take_vector(made.low);
            if (reg == no_register)
                return refuse("more asm operands than registers");
            made.reg = 1U << 6 | reg; /* (VIR_REGISTER_MAKE: a vector) */
            continue;
        }
        if (made.reg != no_register) {
            made.bits = ::codegen::gen::asm_stand_in_bits(r.target, made.reg);
            if (!made.bits)
                continue;
            clobbered |= 1U << made.reg;
        }
        made.reg = take();
        if (made.reg == no_register)
            return refuse("more asm operands than registers");
    }
    for (AsmOperand &o : operands)
        if (o.tied >= 0) {
            o.reg = operands[static_cast<uint32_t>(o.tied)].reg;
            o.bits = operands[static_cast<uint32_t>(o.tied)].bits;
            o.in_out = true;
        }
    auto result = [](const AsmOperand &o) {
        return o.output && (o.kind == AsmKind::Register ||
                            o.kind == AsmKind::VectorRegister);
    };
    /* asm goto: a register output goes through a slot, its register an
       in-out operand and the slot's address another, which the lowering
       stores it to on every way out */
    if (label_count)
        for (AsmOperand &o : operands) {
            if (!result(o))
                continue;
            o.slot = b->slot(16, 16);
            o.slot_reg = take();
            if (o.slot_reg == no_register)
                return refuse("more asm operands than registers");
            if (o.in_out)
                continue;
            /* an input in the same register, tied to the output or put there by a
               letter or a register variable: what the register holds on entry */
            bool from_input = false;
            for (const AsmOperand &other : operands)
                if (!other.output && other.reg == o.reg &&
                    (other.kind == AsmKind::Register ||
                     other.kind == AsmKind::VectorRegister)) {
                    o.value = other.value;
                    from_input = true;
                }
            if (from_input)
                continue;
            if (o.whole)
                o.value = b->load_vector(o.slot, o.type, 16);
            else
                o.value = b->load(
                    {.address = o.slot, .scalar = o.scalar, .align = 16});
        }
    auto descriptor = [](uint32_t i, uint32_t reg, AsmKind kind) {
        return i | reg << 8 | static_cast<uint32_t>(kind) << 16;
    };
    OwnedArray<uint32_t> words;
    words.append(0);
    words.append(0);
    uint32_t results = 0, inputs = 0;
    vir::Type type = vir::Type::Void;
    for (uint32_t i = 0; i < assembled.operands_count(); i++) {
        const AsmOperand &o = operands[i];
        if (!result(o))
            continue;
        if (o.kind == AsmKind::VectorRegister)
            clobbered_vector |= 1U << VIR_REGISTER_NUMBER(o.reg);
        else
            clobbered |= 1U << o.reg;
        if (label_count)
            continue;
        words.append(descriptor(i, o.reg, o.kind) | o.bits);
        results++;
        type = o.type;
    }
    for (uint32_t i = 0; i < assembled.operands_count(); i++) {
        const AsmOperand &o = operands[i];
        if (result(o) && !o.in_out && !label_count)
            continue;
        uint32_t d = descriptor(i, o.reg, o.kind) | o.bits;
        if (result(o))
            d |= asm_in_out;
        words.append(d);
        words.append(o.value.id);
        inputs++;
        if (result(o) && label_count) {
            words.append(descriptor(i, o.slot_reg, AsmKind::OutputSlot));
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
        type = vir::Type::Multi;
    auto word_count = words.size();
    auto write = [&](const AsmOperand &o, Value v) {
        if (o.whole)
            b->store_vector(o.place.address, v, o.place.align);
        else
            b->store(o.place, v);
    };
    if (label_count) {
        OwnedArray<Label> targets;
        for (uint32_t i = 0; i <= label_count; i++)
            targets.append(b->label());
        b->inline_assembly_goto(statement, words.data(), word_count,
                                targets.data(), label_count + 1);
        auto outputs_written = [&]() {
            for (const AsmOperand &o : operands) {
                if (!result(o))
                    continue;
                if (o.whole)
                    write(o, b->load_vector(o.slot, o.type, 16));
                else
                    write(o, b->load({.address = o.slot,
                                      .scalar = o.scalar,
                                      .align = 16}));
            }
        };
        CheckedSpan<const uint32_t> labels =
            a.semantics.items(assembled.labels_first());
        for (uint32_t i = 0; i < label_count; i++) {
            b->place(targets[i + 1]);
            outputs_written();
            b->branch(named_label(labels[i]).label);
        }
        b->place(targets[0]);
        outputs_written();
        return whole.end();
    }
    Value made = b->inline_assembly(statement, words.data(), word_count, type);
    OwnedArray<Value> outputs;
    uint32_t k = 0;
    for (const AsmOperand &o : operands)
        if (result(o)) {
            Value v = made;
            if (results > 1)
                v = b->asm_result(made, o.type, k);
            outputs.append(v);
            k++;
        }
    k = 0;
    for (const AsmOperand &o : operands)
        if (result(o))
            write(o, outputs[k++]);
    return whole.end();
}

} // namespace cplusplus::codegen::virbuild
