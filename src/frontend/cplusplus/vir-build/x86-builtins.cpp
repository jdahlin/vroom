/* x86-builtins: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

/* the operands of a builtin's node: a call's arguments, or the list of a
   type-generic vector builtin (a VectorShuffle node) */
struct Operands {
    uint32_t first, count;
};

static Operands builtin_operands(const SemanticNode &n)
{
    if (n.kind == SemanticNode::Kind::Call) {
        auto call = n.as<SemanticNode::Kind::Call>();
        return {.first = call.arguments_first(),
                .count = call.arguments_count()};
    }
    auto shuffle = n.as<SemanticNode::Kind::VectorShuffle>();
    return {.first = shuffle.lanes_first(), .count = shuffle.lanes_count()};
}

/* [expr.new]: the allocation function's call, then the object's
   initialization in the memory it returned (skipped for a null pointer
   when the function may return one, /20) */
Value Emitter::stencil_call(const SemanticNode &n, const Stencil &s,
                            Optional<const Address &> into)
{
    const Operands operands = builtin_operands(n);
    auto rounded = [this](QualifiedType t) {
        return (a.size_of_type(t) + 15) & ~uint64_t{15};
    };
    NodeList items = a.semantics.nodes(operands.first);
    bool returns = !(record(n.type).kind == Type::Kind::Fundamental &&
                     record(n.type).fundamental == FundamentalType::Void);
    uint64_t result_size = 0;
    if (returns)
        result_size = rounded(n.type);
    uint64_t size = result_size;
    for (uint32_t i = 0; i < operands.count; i++)
        if (s.in_block & (1u << i))
            size += rounded(node(items[i]).type);
    if (!size)
        size = 16;
    Value block = b->slot(size, 16);
    uint64_t at = result_size;
    for (uint32_t i = 0; i < operands.count; i++) {
        if (!(s.in_block & (1u << i)))
            continue;
        QualifiedType t = node(items[i]).type;
        Value to = b->offset(block, static_cast<int64_t>(at));
        Scalar piece = Scalar::I64;
        if (in_memory(t)) {
            if (!initialize({.at = to, .align = 16}, t, items[i]))
                return {};
        } else if (scalar_of(t, piece)) {
            Value v = value(items[i]);
            if (!v)
                return {};
            b->store({.address = to, .scalar = piece, .align = 16}, v);
        } else {
            return refused("a builtin's argument of this type");
        }
        at += rounded(t);
    }
    b->stencil(s.record, block);
    if (!returns)
        return {};
    Scalar piece = Scalar::I64;
    if (!in_memory(n.type)) {
        if (!scalar_of(n.type, piece))
            return refused("a builtin's result of this type");
        return b->load({.address = block, .scalar = piece, .align = 16});
    }
    Address out;
    if (into)
        out = *into;
    else
        out = temporary_object(n.type);
    copy_object(out, {.at = block, .align = 16}, n.type);
    return out.at;
}

void Emitter::vector_operator(const Address &x, vir::Type type, uint32_t code,
                              const Address &first, const Address &second)
{
    Value l = b->load_vector(first.at, type, first.align);
    Value m = l;
    if (second.at.id != first.at.id)
        m = b->load_vector(second.at, type, second.align);
    b->store_vector(x.at, b->x86(type, l, m, code), x.align);
}

void Emitter::shuffled(const Address &x, const ::codegen::X86Shuffle &s,
                       const Address &first, const Address &second)
{
    std::array<Value, 2> v;
    for (size_t i = 0; i < 2; i++) {
        int from = s.first;
        if (i)
            from = s.second;
        if (from < 0) {
            v[1] = v[0];
            break;
        }
        const Address *at = &first;
        if (from)
            at = &second;
        v[i] = b->load_vector(at->at, vir::Type::I64x2, at->align);
        for (int k = 0; k < s.steps; k++)
            v[i] = b->x86(vir::Type::I64x2, v[i], v[i],
                          s.before[i][static_cast<size_t>(k)]);
    }
    b->store_vector(x.at, b->x86(vir::Type::I64x2, v[0], v[1], s.code),
                    x.align);
}

Value Emitter::operator_call(const SemanticNode &n,
                             const ::codegen::X86Operator &op,
                             Optional<const Address &> into)
{
    const Operands operands = builtin_operands(n);
    using Kind = ::codegen::X86Operator::Kind;
    NodeList items = a.semantics.nodes(operands.first);
    std::array<Address, 2> x;
    uint32_t vectors = op.operands;
    if (op.kind == Kind::Count)
        vectors = 1;
    for (uint32_t i = 0; i < vectors; i++)
        if (!materialize(items[i], x[i]))
            return {};
    if (vectors == 1)
        x[1] = x[0];
    Value count;
    if (op.kind == Kind::Count) {
        count = value(items[1]);
        if (!count)
            return {};
        count = b->low_lane(count);
    }
    if (op.kind == Kind::Scalar) {
        vir::Type from = integer_vector(a.size_of_type(node(items[0]).type));
        if (from == vir::Type::Void)
            return refused("an operator on this vector");
        Value l = b->load_vector(x[0].at, from, x[0].align);
        return b->x86(vir::Type::I32, l, l, op.code);
    }
    uint64_t bytes = a.size_of_type(n.type);
    Address out;
    if (into && into->align >= 8)
        out = *into;
    else
        out = temporary_object(n.type);
    vir::Type type = integer_vector(bytes);
    uint64_t step = bytes;
    if (type == vir::Type::Void) {
        type = vir::Type::I64x2;
        step = 16;
    }
    for (uint64_t at = 0; at < bytes; at += step) {
        auto part = [&](const Address &whole) {
            if (!at)
                return whole;
            return Address{.at = b->offset(whole.at, static_cast<int64_t>(at)),
                           .align = align_at(whole.align, at)};
        };
        Address to = part(out), first = part(x[0]);
        if (op.kind == Kind::Count) {
            Value l = b->load_vector(first.at, type, first.align);
            b->store_vector(to.at, b->x86(type, l, count, op.code), to.align);
            continue;
        }
        Address second = first;
        if (vectors > 1)
            second = part(x[1]);
        vector_operator(to, type, op.code, first, second);
    }
    if (into && into->at.id != out.at.id) {
        copy_object(*into, out, n.type);
        return into->at;
    }
    return out.at;
}

/* the template, the registers of the outputs (rax 0, rcx 1, rdx 2) in
   order, and how the one argument is passed */
struct X86Instruction {
    const char *name, *text;
    uint8_t arguments, outputs;
    /* the argument is a value whose address the template is given */
    bool by_address;
};

static constexpr std::array<X86Instruction, 13> x86_instructions = {{
    {.name = "_mm_pause",
     .text = "pause",
     .arguments = 0,
     .outputs = 0,
     .by_address = false},
    {.name = "_mm_lfence",
     .text = "lfence",
     .arguments = 0,
     .outputs = 0,
     .by_address = false},
    {.name = "_mm_mfence",
     .text = "mfence",
     .arguments = 0,
     .outputs = 0,
     .by_address = false},
    {.name = "_mm_sfence",
     .text = "sfence",
     .arguments = 0,
     .outputs = 0,
     .by_address = false},
    {.name = "_mm_clflush",
     .text = "clflush (%q0)",
     .arguments = 1,
     .outputs = 0,
     .by_address = false},
    {.name = "_m_prefetch",
     .text = "prefetcht0 (%q0)",
     .arguments = 1,
     .outputs = 0,
     .by_address = false},
    {.name = "_m_prefetchw",
     .text = "prefetchw (%q0)",
     .arguments = 1,
     .outputs = 0,
     .by_address = false},
    {.name = "_mm_setcsr",
     .text = "ldmxcsr (%q0)",
     .arguments = 1,
     .outputs = 0,
     .by_address = true},
    {.name = "_mm_getcsr",
     .text = "stmxcsr (%q0)",
     .arguments = 0,
     .outputs = 0,
     .by_address = true},
    {.name = "__rdtsc",
     .text = "rdtsc",
     .arguments = 0,
     .outputs = 2,
     .by_address = false},
    {.name = "__builtin_ia32_pause",
     .text = "pause",
     .arguments = 0,
     .outputs = 0,
     .by_address = false},
    {.name = "__builtin_ia32_rdtsc",
     .text = "rdtsc",
     .arguments = 0,
     .outputs = 2,
     .by_address = false},
    {.name = "__builtin_ia32_rdtscp",
     .text = "rdtscp",
     .arguments = 1,
     .outputs = 3,
     .by_address = false},
}};

bool Emitter::x86_instruction(const SemanticNode &n, const Name &name,
                              Value &out)
{
    const Operands operands = builtin_operands(n);
    Optional<const X86Instruction &> k;
    for (const X86Instruction &x : x86_instructions)
        if (name == x.name && operands.count == x.arguments)
            k = x;
    if (!k)
        return false;
    NodeList items = a.semantics.nodes(operands.first);
    /* (rax, rdx, then rdtscp's rcx) */
    constexpr std::array<uint32_t, 3> registers = {0, 2, 1};
    bool getcsr = k->by_address && !k->arguments;
    /* rdtscp's argument is stored to, not read by the template */
    bool input = (k->arguments && !k->outputs) || getcsr;
    Value held, argument_value;
    if (k->arguments) {
        argument_value = value(items[0]);
        if (!argument_value)
            return true;
        held = argument_value;
    }
    if (k->by_address) {
        held = b->slot(4, 4);
        if (!getcsr)
            b->store({.address = held, .scalar = Scalar::U32, .align = 4},
                     argument_value);
    }
    uint32_t statement = 0;
    if (!r.unit.machine_asm(k->text, k->outputs, input, &statement)) {
        refuse("an instruction of this target");
        return true;
    }
    OwnedArray<uint32_t> words;
    words.append(k->outputs);
    words.append(static_cast<uint32_t>(input));
    uint32_t clobbered = 0;
    for (uint32_t i = 0; i < k->outputs; i++) {
        words.append(i | registers[i] << 8);
        clobbered |= 1U << registers[i];
    }
    if (input) {
        words.append(0);
        words.append(held.id);
    }
    words.append(clobbered);
    words.append(0);
    vir::Type type = vir::Type::Void;
    if (k->outputs)
        type = vir::Type::Multi;
    Value made =
        b->inline_assembly(statement, words.data(), words.size(), type);
    if (getcsr)
        out = b->load({.address = held, .scalar = Scalar::U32, .align = 4});
    if (!k->outputs)
        return true;
    std::array<Value, 3> result;
    for (uint32_t i = 0; i < k->outputs; i++)
        result[i] = b->asm_result(made, vir::Type::I32, i);
    if (k->arguments)
        b->store({.address = argument_value, .scalar = Scalar::U32, .align = 4},
                 result[2]);
    Value low = b->convert(result[0], Scalar::U32, Scalar::U64);
    Value high = b->convert(result[1], Scalar::U32, Scalar::U64);
    out = b->binary(::codegen::gen::Binary::Or, low,
                    b->binary(::codegen::gen::Binary::Shl, high,
                              b->integer(vir::Type::I64, 32), false, false),
                    false, false);
    return true;
}

bool Emitter::blend_bytes(const SemanticNode &n, Optional<const Address &> into,
                          Value &out)
{
    const Operands operands = builtin_operands(n);
    uint32_t greater = 0;
    if (!::codegen::x64_operator_named("pcmpgtb", -1, &greater)) {
        refuse("an operator on this vector");
        return false;
    }
    NodeList items = a.semantics.nodes(operands.first);
    std::array<Address, 3> x;
    std::array<Value, 3> v;
    for (size_t i = 0; i < 3; i++) {
        if (!materialize(items[i], x[i]))
            return false;
        v[i] = b->load_vector(x[i].at, vir::Type::I64x2, x[i].align);
    }
    Address to;
    if (into)
        to = *into;
    else
        to = temporary_object(n.type);
    Value mask = b->x86(vir::Type::I64x2,
                        b->splat(b->integer(vir::Type::I64, 0)), v[2], greater);
    b->store_vector(to.at, b->bit_select(vir::Type::I64x2, mask, v[1], v[0]),
                    to.align);
    out = to.at;
    return true;
}

bool Emitter::x86_lanes(const SemanticNode &n, const Name &whole,
                        Optional<const Address &> into, Value &out)
{
    const Operands operands = builtin_operands(n);
    constexpr size_t prefix = sizeof("__builtin_ia32_") - 1;
    if (!whole.starts_with("__builtin_ia32_"))
        return false;
    Name name = {.text = whole.text + prefix, .length = whole.length - prefix};
    bool extract = name.starts_with("vec_ext_");
    bool insert = name.starts_with("vec_set_");
    bool dword = name == "pshufd", low = name == "pshuflw";
    bool high = name == "pshufhw", two = name == "shufps";
    bool left_bytes = name == "pslldqi128_byteshift";
    bool right_bytes = name == "psrldqi128_byteshift";
    bool to_int = name == "cvttps2dq" || name == "cvttpd2dq";
    bool left =
        name == "psllwi128" || name == "pslldi128" || name == "psllqi128";
    bool right =
        name == "psrlwi128" || name == "psrldi128" || name == "psrlqi128";
    bool arithmetic = name == "psrawi128" || name == "psradi128";
    bool largest = name == "maxps", smallest = name == "minps";
    bool not_le = name == "cmpnleps", undefined = name == "undef128";
    if (name == "emms")
        return true;
    if (!(extract || insert || dword || low || high || two || left_bytes ||
          right_bytes || to_int || left || right || arithmetic || largest ||
          smallest || not_le || undefined))
        return false;
    NodeList items = a.semantics.nodes(operands.first);
    auto fail = [this] {
        refuse("an operator on this vector");
        return false;
    };
    /* the vector operands, and the immediate or count that follows them */
    std::array<Address, 2> x;
    uint32_t vectors = 0;
    while (vectors < operands.count && vectors < 2 &&
           vector(node(items[vectors]).type)) {
        if (!materialize(items[vectors], x[vectors]))
            return false;
        vectors++;
    }
    uint64_t immediate = 0;
    bool needs_immediate = extract || insert || dword || low || high || two ||
                           left_bytes || right_bytes;
    if (needs_immediate) {
        const SemanticNode &last = node(items[operands.count - 1]);
        if (last.evaluation != Constness::Constant)
            return fail();
        immediate = last.value;
    }
    QualifiedType t = n.type;
    if (vectors)
        t = node(items[0]).type;
    Scalar s = Scalar::U8;
    if (!undefined && !scalar_of(record(t).operand, s))
        return fail();
    if (extract) {
        out = load_lane(x[0], s, immediate & (record(t).bound - 1));
        return true;
    }
    QualifiedType result = n.type;
    Address to;
    if (into)
        to = *into;
    else
        to = temporary_object(result);
    out = to.at;
    auto put = [&](uint64_t i, Scalar as, Value v) {
        uint64_t at = i * ::codegen::gen::scalar_size(as);
        b->store({.address = b->offset(to.at, static_cast<int64_t>(at)),
                  .scalar = as,
                  .align = align_at(to.align, at)},
                 v);
    };
    if (undefined) {
        for (uint64_t i = 0; i < 2; i++)
            put(i, Scalar::U64, b->integer(vir::Type::I64, 0));
        return true;
    }
    uint64_t lanes = record(t).bound;
    if (to_int) {
        /* (cvttpd2dq: the upper two lanes are zero) */
        for (uint64_t i = 0; i < 4; i++) {
            if (i >= lanes) {
                put(i, Scalar::I32, b->integer(vir::Type::I32, 0));
                continue;
            }
            /* out of range or NaN: the integer indefinite value */
            Value v = load_lane(x[0], s, i);
            vir::Type from = ::codegen::gen::scalar_type(s);
            double below = -2147483904.0;
            if (s == Scalar::F64)
                below = -2147483649.0;
            Value above_low =
                b->compare(Compare::Gt, v, b->floating(from, below), true);
            Value under_high = b->compare(
                Compare::Lt, v, b->floating(from, 2147483648.0), true);
            Value in = b->binary(::codegen::gen::Binary::And, above_low,
                                 under_high, false, false);
            put(i, Scalar::I32,
                choose(in, b->convert(v, s, Scalar::I32),
                       b->integer(vir::Type::I32, INT32_MIN)));
        }
        return true;
    }
    if (left || right || arithmetic) {
        uint64_t width = uint64_t{8} * ::codegen::gen::scalar_size(s);
        Scalar as = Scalar::U16;
        if (width == 32)
            as = Scalar::U32;
        else if (width == 64)
            as = Scalar::U64;
        if (arithmetic && width == 16)
            as = Scalar::I16;
        else if (arithmetic)
            as = Scalar::I32;
        {
            const SemanticNode &c = node(items[1]);
            const char *mnemonic = "psllw";
            static constexpr std::array<std::array<const char *, 3>, 3> shifts =
                {{{"psllw", "pslld", "psllq"},
                  {"psrlw", "psrld", "psrlq"},
                  {"psraw", "psrad", "psrad"}}};
            size_t kind = 0;
            if (right)
                kind = 1;
            if (arithmetic)
                kind = 2;
            size_t lane = 0;
            if (width == 32)
                lane = 1;
            else if (width == 64)
                lane = 2;
            mnemonic = shifts[kind][lane];
            int constant_count = -1;
            if (c.evaluation == Constness::Constant) {
                constant_count = 255;
                if (c.value < 255)
                    constant_count = static_cast<int>(c.value);
            }
            uint32_t code = 0;
            if (::codegen::x64_operator_named(mnemonic, constant_count,
                                              &code) &&
                to.align >= 8) {
                Value v = b->load_vector(x[0].at, vir::Type::I64x2, x[0].align);
                Value second = v;
                if (constant_count < 0) {
                    Value amount = value(items[1]);
                    if (!amount)
                        return false;
                    second = b->low_lane(amount);
                }
                b->store_vector(
                    to.at, b->x86(vir::Type::I64x2, v, second, code), to.align);
                return true;
            }
        }
        Value count = value(items[1]);
        if (!count)
            return false;
        Value over = b->compare(
            Compare::Gt, count,
            b->integer(vir::Type::I32, static_cast<int64_t>(width - 1)), false);
        if (arithmetic)
            count = choose(
                over,
                b->integer(vir::Type::I32, static_cast<int64_t>(width - 1)),
                count);
        Value amount = b->convert(count, Scalar::U32, as);
        for (uint64_t i = 0; i < lanes; i++) {
            Value v = load_lane(x[0], as, i);
            auto op = ::codegen::gen::Binary::Shr;
            if (left)
                op = ::codegen::gen::Binary::Shl;
            v = b->binary(op, v, amount, arithmetic, false);
            if (!arithmetic)
                v = choose(over, b->integer(::codegen::gen::scalar_type(as), 0),
                           v);
            put(i, as, v);
        }
        return true;
    }
    if (largest || smallest || not_le) {
        Compare c = Compare::Gt;
        if (smallest)
            c = Compare::Lt;
        else if (not_le)
            c = Compare::Le;
        for (uint64_t i = 0; i < lanes; i++) {
            Value p = load_lane(x[0], s, i), q = load_lane(x[1], s, i);
            Value truth_value = b->compare(c, p, q, true);
            if (not_le)
                put(i, Scalar::I32,
                    b->binary(::codegen::gen::Binary::Xor,
                              lane_mask(truth_value, Scalar::I32),
                              b->integer(vir::Type::I32, -1), false, false));
            else {
                Value first_bits = b->bitcast(p, vir::Type::I32);
                Value second_bits = b->bitcast(q, vir::Type::I32);
                put(i, Scalar::I32,
                    choose(truth_value, first_bits, second_bits));
            }
        }
        return true;
    }
    if (left_bytes || right_bytes) {
        uint64_t by = immediate & 0xff;
        for (uint64_t i = 0; i < 16; i++) {
            Value v = b->integer(vir::Type::I32, 0);
            if (left_bytes && i >= by)
                v = load_lane(x[0], Scalar::U8, i - by);
            else if (right_bytes && i + by < 16)
                v = load_lane(x[0], Scalar::U8, i + by);
            put(i, Scalar::U8, v);
        }
        return true;
    }
    Value inserted;
    if (insert) {
        inserted = value(items[1]);
        if (!inserted)
            return false;
    }
    for (uint64_t i = 0; i < lanes; i++) {
        const Address *source = &x[0];
        uint64_t from = i;
        if (dword || (low && i < 4))
            from = immediate >> (2 * i) & 3;
        else if (high && i >= 4)
            from = 4 + (immediate >> (2 * (i - 4)) & 3);
        else if (two) {
            from = immediate >> (2 * i) & 3;
            if (i >= 2)
                source = &x[1];
        }
        if (insert && i == (immediate & (lanes - 1)))
            put(i, s, inserted);
        else
            put(i, s, load_lane(*source, s, from));
    }
    return true;
}

} // namespace cplusplus::codegen::virbuild
