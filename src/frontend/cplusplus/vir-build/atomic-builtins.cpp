/* atomic-builtins: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

/* [ext:gnu_va_arg] the address of the list an expression designates: the
   object of AAPCS64's structure or x86-64's array, or the pointer to the
   latter's element that a parameter or an argument is */
Value Emitter::va_list_address(SemanticIndex index)
{
    const SemanticNode &n = node(index);
    if (n.kind == SemanticNode::Kind::Conversion &&
        n.conversion() == ConversionKind::LvalueToRvalue &&
        (va_list_record(n.type) || apple_va_list(n.type) ||
         (r.windows && record(n.type).kind == Type::Kind::Pointer)))
        return va_list_address(
            n.as<SemanticNode::Kind::Conversion>().operand());
    if (n.category == ValueCategory::Prvalue)
        return value(index);
    Address x;
    if (!address_of(index, x))
        return {};
    /* (Windows x64's list is a char *, the object itself) */
    if (record(n.type).kind == Type::Kind::Pointer && !r.windows)
        return b->load({.address = x.at, .scalar = Scalar::Ptr, .align = 8});
    return x.at;
}

bool Emitter::va_argument(const SemanticNode &n, Address &x)
{
    auto va_arg_node = n.as<SemanticNode::Kind::VaArg>();
    Argument as;
    if (!argument_of(n.type, false, as) || as.indirect)
        return refuse("a va_arg of this type");
    Passing p = ::codegen::gen::PassingRules::unnamed(as.passing);
    if (!as.aggregate) {
        p = {};
        p.kind = Passing::Kind::Registers;
        p.pieces = 1;
        p.size = ::codegen::gen::scalar_size(as.scalar);
        p.align = static_cast<uint32_t>(p.size);
        p.classes[0] = vir::VirClassInt;
        if (as.scalar == Scalar::F32)
            p.classes[0] = vir::VirClassF32;
        else if (as.scalar == Scalar::F64)
            p.classes[0] = vir::VirClassF64;
    }
    Value list = va_list_address(va_arg_node.list());
    if (!list)
        return false;
    Value at = b->next_argument(list, p);
    if (!at)
        return refuse("a va_arg on this target");
    /* (the lists hand out whole words) */
    x = {.at = at, .align = std::min(p.align, 8U)};
    return true;
}

/* [ext:clang_atomic] what builtin()'s own cases leave: the initialization,
   the compare-exchange and atomics of floating types; every access
   sequentially consistent */
QualifiedType Emitter::atomic_held(SemanticIndex pointer) const
{
    QualifiedType t = node(pointer).type;
    if (record(t).kind != Type::Kind::Pointer)
        return {};
    QualifiedType held = record(t).operand;
    if (record(held).kind == Type::Kind::Atomic)
        return record(held).operand;
    return held;
}

Value Emitter::atomic_operand(SemanticIndex item, Scalar to)
{
    Scalar from = to;
    if (!scalar_of(node(item).type, from))
        return refused("an atomic operand of another width");
    Value v = value(item);
    /* [conv.bool]: not the low byte of an integer */
    if (v && from != to && to == Scalar::Bool)
        return truth(v, from);
    if (v && from != to)
        return b->convert(v, from, to);
    return v;
}

Value Emitter::atomic_bits(SemanticIndex item, QualifiedType held,
                           uint32_t size)
{
    Scalar s = Scalar::I64;
    if (in_memory(held)) {
        Value at = b->slot(size, size);
        if (!initialize({.at = at, .align = size}, held, item))
            return {};
        return b->load(
            {.address = at, .scalar = atomic_scalar(size), .align = size});
    }
    if (!scalar_of(held, s))
        return refused("an atomic operand of another width");
    Value v = atomic_operand(item, s);
    if (!v)
        return {};
    if (s == Scalar::Ptr)
        return b->difference(v, b->integer(vir::Type::Ptr, 0));
    if (::codegen::gen::scalar_is_float(s))
        return b->bitcast(v, ::codegen::gen::scalar_type(atomic_scalar(size)));
    if (s == Scalar::Bool)
        return b->convert(v, s, Scalar::U8);
    return v;
}

/* [ext:gnu_library_builtins] an access libatomic makes, through its functions
   of any size: they take the size, the object's address, the operands'
   addresses and the memory orders.  by_address: the call has those addresses
   (GNU's forms without _n), else values; the initialization is no atomic
   access */
Value Emitter::atomic_library_call(const SemanticNode &n, Runtime helper,
                                   QualifiedType held, bool by_address,
                                   bool initialization,
                                   Optional<const Address &> into)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    const uint32_t given = call_node.arguments_count();
    const bool exchange_if = helper == Runtime::AtomicCompareExchange;
    const bool gives_old = !by_address && (helper == Runtime::AtomicLoad ||
                                           helper == Runtime::AtomicExchange);
    /* the operands after the object */
    uint32_t operands = 1;
    if (exchange_if || (by_address && helper == Runtime::AtomicExchange))
        operands = 2;
    else if (gives_old && helper == Runtime::AtomicLoad)
        operands = 0;
    std::array<Value, 6> passed;
    uint32_t count = 0;
    passed[count++] = word(a.size_of_type(held));
    passed[count++] = value(items[0]);
    for (uint32_t i = 1; i <= operands; i++) {
        /* (expected is an address in every form) */
        if (by_address || (exchange_if && i == 1)) {
            passed[count++] = value(items[i]);
            continue;
        }
        Address x = temporary_object(held);
        if (initialization)
            x = {.at = passed[1], .align = align_of(held)};
        if (!initialize(x, held, items[i]))
            return {};
        passed[count++] = x.at;
    }
    if (initialization || *why)
        return {};
    Address old;
    if (gives_old) {
        old = temporary_object(held);
        if (into)
            old = *into;
        passed[count++] = old.at;
    }
    /* (GNU's weak, before the orders, is evaluated: the function is the
       strong one) */
    const uint32_t orders = 1 + static_cast<uint32_t>(exchange_if);
    for (uint32_t i = operands + 1; i < given - orders; i++)
        if (!discard(items[i]))
            return {};
    for (uint32_t i = given - orders; i < given; i++) {
        const Value order = atomic_operand(items[i], Scalar::I32);
        if (!order)
            return {};
        passed[count++] = b->to_piece(order, Scalar::I32);
    }
    Signature signature;
    if (r.windows)
        signature.microsoft();
    if (exchange_if)
        signature.result(Scalar::Bool);
    signature.parameter(Scalar::I64);
    for (uint32_t i = 1; i < count - orders; i++)
        signature.parameter(Scalar::Ptr);
    for (uint32_t i = 0; i < orders; i++)
        signature.parameter(Scalar::I32);
    Value result =
        b->call(b->symbol_address(::codegen::gen::runtime_reference(helper)),
                signature, passed.data(), count, Scalar::Bool, exchange_if);
    if (!gives_old)
        return result;
    Scalar s = Scalar::I64;
    if (in_memory(held))
        return old.at;
    if (!scalar_of(held, s))
        return refused("an atomic object of this type");
    return b->load({.address = old.at, .scalar = s, .align = old.align});
}

Value Emitter::atomic_builtin(const SemanticNode &n, Name name,
                              Optional<const Address &> into, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    handled = false;
    bool c11 = name.starts_with("__c11_atomic_");
    if (!c11 && !name.starts_with("__atomic_"))
        return {};
    Name what = name.from(9);
    if (c11)
        what = name.from(13);
    bool initialization =
        c11 && what == "init" && call_node.arguments_count() == 2;
    bool exchange_if_c11 =
        c11 && call_node.arguments_count() == 5 &&
        (what == "compare_exchange_strong" || what == "compare_exchange_weak");
    bool exchange_if_n = !c11 && call_node.arguments_count() == 6 &&
                         what == "compare_exchange_n";
    bool exchange_if_at =
        !c11 && call_node.arguments_count() == 6 && what == "compare_exchange";
    bool exchange_if = exchange_if_c11 || exchange_if_n || exchange_if_at;
    bool load = (c11 && what == "load" && call_node.arguments_count() == 2) ||
                (!c11 && what == "load_n" && call_node.arguments_count() == 2);
    bool store =
        (c11 && what == "store" && call_node.arguments_count() == 3) ||
        (!c11 && what == "store_n" && call_node.arguments_count() == 3);
    bool swap =
        (c11 && what == "exchange" && call_node.arguments_count() == 3) ||
        (!c11 && what == "exchange_n" && call_node.arguments_count() == 3);
    /* GNU's: the values through pointers */
    bool load_at = !c11 && what == "load" && call_node.arguments_count() == 3;
    bool store_at = !c11 && what == "store" && call_node.arguments_count() == 3;
    bool swap_at =
        !c11 && what == "exchange" && call_node.arguments_count() == 4;
    bool before_add = what == "fetch_add" && call_node.arguments_count() == 3;
    bool before_subtract =
        what == "fetch_sub" && call_node.arguments_count() == 3;
    bool after_add =
        !c11 && what == "add_fetch" && call_node.arguments_count() == 3;
    bool after_subtract =
        !c11 && what == "sub_fetch" && call_node.arguments_count() == 3;
    bool add = before_add || after_add;
    bool subtract = before_subtract || after_subtract;
    /* and, or, xor and nand: the operator, and whether the value before is
       the result */
    Binary bit = Binary::And;
    bool nand = what == "fetch_nand" || (!c11 && what == "nand_fetch");
    bool bits_before = false, bits = nand;
    if (nand)
        bits_before = what == "fetch_nand";
    struct Bitwise {
        const char *before, *after;
        Binary op;
    };
    static constexpr std::array<Bitwise, 3> bitwise = {
        {{.before = "fetch_and", .after = "and_fetch", .op = Binary::And},
         {.before = "fetch_or", .after = "or_fetch", .op = Binary::Or},
         {.before = "fetch_xor", .after = "xor_fetch", .op = Binary::Xor}}};
    for (const auto &x : bitwise)
        if (what == x.before || (!c11 && what == x.after)) {
            bits = true;
            bits_before = what == x.before;
            bit = x.op;
        }
    bits = bits && call_node.arguments_count() == 3;
    if (!(initialization || exchange_if || load || store || swap || load_at ||
          store_at || swap_at || add || subtract || bits))
        return {};
    QualifiedType held = atomic_held(items[0]);
    if (!held.unqualified())
        return {};
    Scalar s = Scalar::I64;
    bool object = in_memory(held);
    if (!object && !scalar_of(held, s))
        return {};
    bool pointer = !object && s == Scalar::Ptr;
    /* (builtin() has some of the integer additions) */
    if ((add || subtract) && !pointer &&
        (object || s == Scalar::Bool || ::codegen::gen::scalar_is_float(s)))
        return {};
    uint64_t bytes = a.size_of_type(held);
    if (bits && (object || pointer || s == Scalar::Bool ||
                 ::codegen::gen::scalar_is_float(s)))
        return {};
    /* (as clang: libatomic for other sizes and for an object less aligned
       than its size) */
    if ((bytes != 1 && bytes != 2 && bytes != 4 && bytes != 8) ||
        (record(record(node(items[0]).type).operand).kind !=
             Type::Kind::Atomic &&
         align_of(held) < bytes)) {
        if (add || subtract || bits)
            return {};
        handled = true;
        const bool by_address =
            load_at || store_at || swap_at || exchange_if_at;
        Runtime helper = Runtime::AtomicStore;
        if (exchange_if)
            helper = Runtime::AtomicCompareExchange;
        else if (load || load_at)
            helper = Runtime::AtomicLoad;
        else if (swap || swap_at)
            helper = Runtime::AtomicExchange;
        return atomic_library_call(n, helper, held, by_address, initialization,
                                   into);
    }
    auto size = static_cast<uint32_t>(bytes);
    handled = true;
    auto op_at = [&](Value x, Value y) {
        return b->binary(Binary::Add, x, y, false, false);
    };
    Value at = value(items[0]);
    if (!at)
        return {};
    Scalar same_size = atomic_scalar(size);
    Place raw = {.address = at, .scalar = same_size, .align = size};
    auto through = [&](Value pointer_value) {
        return Place{
            .address = pointer_value, .scalar = same_size, .align = size};
    };
    Value null = b->integer(vir::Type::Ptr, 0);
    /* (SPEC-vir.md: a narrow atomic gives its bytes zero-extended) */
    auto narrowed = [&](Value v) {
        if (size >= 4)
            return v;
        return b->convert(v, Scalar::I32, same_size);
    };
    /* the bits read, as the held type: a class at into or a temporary */
    auto value_of = [&](Value v) -> Value {
        if (object) {
            Address x;
            if (into)
                x = *into;
            else
                x = temporary_object(held);
            b->store(through(x.at), narrowed(v));
            return x.at;
        }
        if (pointer)
            return b->offset(null, v);
        if (::codegen::gen::scalar_is_float(s))
            return b->bitcast(v, ::codegen::gen::scalar_type(s));
        if (size >= 4)
            return v;
        return b->convert(v, Scalar::I32, s);
    };
    if (add || subtract) {
        Scalar by = Scalar::I64;
        if (!scalar_of(node(items[1]).type, by))
            return refused("an atomic operand of another width");
        Value amount = value(items[1]);
        if (!amount || !discard(items[2]))
            return {};
        amount = b->convert(amount, by, Scalar::I64);
        /* (__c11 counts a pointer's objects, GNU's bytes) */
        if (c11 && pointer)
            amount = op(Binary::Mul, amount,
                        word(a.size_of_type(record(held).operand)));
        if (subtract)
            amount = op(Binary::Sub, word(0), amount);
        Value delta = amount;
        if (size < 8)
            delta = b->convert(amount, Scalar::I64, same_size);
        Value old = b->atomic_add(raw, delta);
        if (before_add || before_subtract)
            return value_of(old);
        return value_of(op_at(old, delta));
    }
    if (bits) {
        Scalar by = Scalar::I64;
        if (!scalar_of(node(items[1]).type, by))
            return refused("an atomic operand of another width");
        Value operand = value(items[1]);
        if (!operand || !discard(items[2]))
            return {};
        operand = b->convert(operand, by, same_size);
        /* a compare and swap until no other write came between */
        Place held_old = {
            .address = b->slot(size, size), .scalar = same_size, .align = size};
        b->store(held_old, narrowed(b->atomic_load(raw)));
        Label again = b->label(), done = b->label();
        b->branch(again);
        b->place(again);
        Value old = b->load(held_old);
        if (size < 4)
            old = b->convert(old, same_size, Scalar::U32);
        vir::Type word_type = vir::Type::I32;
        if (size == 8)
            word_type = vir::Type::I64;
        Value made = b->binary(bit, old, operand, false, false);
        if (nand)
            made = b->binary(Binary::Xor, made, b->integer(word_type, -1),
                             false, false);
        Value seen = b->atomic_compare_exchange(raw, old, narrowed(made));
        b->store(held_old, narrowed(seen));
        b->branch_if(b->compare(Compare::Eq, seen, old, false), done, again);
        b->place(done);
        if (bits_before)
            return value_of(old);
        return value_of(made);
    }
    Value expected_at, desired, result_at;
    uint32_t orders = 1;
    if (exchange_if) {
        expected_at = value(items[1]);
        if (!expected_at)
            return {};
        if (exchange_if_at) {
            Value from = value(items[2]);
            if (!from)
                return {};
            desired = b->load(through(from));
        } else {
            desired = atomic_bits(items[2], held, size);
        }
        orders = 3;
    } else if (load_at) {
        result_at = value(items[1]);
        orders = 2;
    } else if (store_at || swap_at) {
        Value from = value(items[1]);
        if (!from)
            return {};
        desired = b->load(through(from));
        orders = 2;
        if (swap_at) {
            result_at = value(items[2]);
            orders = 3;
        }
    } else if (!load) {
        desired = atomic_bits(items[1], held, size);
        orders = 2;
    }
    if (*why)
        return {};
    /* the memory orders and weak are evaluated */
    for (uint32_t i = orders; i < call_node.arguments_count(); i++)
        if (!discard(items[i]))
            return {};
    if (initialization) {
        b->store(raw, desired);
        return {};
    }
    if (load)
        return value_of(b->atomic_load(raw));
    if (load_at) {
        b->store(through(result_at), narrowed(b->atomic_load(raw)));
        return {};
    }
    if (store || store_at) {
        b->atomic_store(raw, desired);
        return {};
    }
    if (swap)
        return value_of(b->atomic_exchange(raw, desired));
    if (swap_at) {
        b->store(through(result_at),
                 narrowed(b->atomic_exchange(raw, desired)));
        return {};
    }
    Value expected = b->load(through(expected_at));
    Value old = b->atomic_compare_exchange(raw, expected, desired);
    Value seen = expected;
    if (size < 4)
        seen = b->convert(expected, same_size, Scalar::U32);
    Value same = b->compare(Compare::Eq, old, seen, false);
    /* the old value written to expected on failure alone */
    Label failed = b->label(), done = b->label();
    b->branch_if(same, done, failed);
    b->place(failed);
    b->store(through(expected_at), narrowed(old));
    b->branch(done);
    b->place(done);
    return same;
}

/* the larger or smaller of the word at p and operand (4 or 8 bytes) stored by
   a compare and swap, repeated until no other write came between; the value
   before is the result */
Value Emitter::atomic_extremum(const Place &p, Value operand, bool larger,
                               Scalar held, Value &stored)
{
    uint32_t size = ::codegen::gen::scalar_size(p.scalar);
    const bool is_signed = ::codegen::gen::scalar_is_signed(held);
    /* (a byte or halfword is held unsigned in memory: the compare reads it
       as the type the operand has) */
    const bool narrow = size < 4;
    Place held_old = {
        .address = b->slot(size, size), .scalar = p.scalar, .align = size};
    Place chosen = {
        .address = b->slot(size, size), .scalar = p.scalar, .align = size};
    b->store(held_old, b->atomic_load(p));
    Label again = b->label(), replace = b->label(), join = b->label(),
          done = b->label();
    b->branch(again);
    b->place(again);
    Value old = b->load(held_old);
    b->store(chosen, old);
    Value seen = old;
    if (narrow)
        seen = b->convert(old, p.scalar, held);
    Compare order = Compare::Lt;
    if (larger)
        order = Compare::Gt;
    b->branch_if(b->compare(order, operand, seen, is_signed), replace, join);
    b->place(replace);
    b->store(chosen, operand);
    b->branch(join);
    b->place(join);
    Value seen_now = b->atomic_compare_exchange(p, old, b->load(chosen));
    b->store(held_old, seen_now);
    b->branch_if(b->compare(Compare::Eq, seen_now, old, false), done, again);
    b->place(done);
    stored = b->load(chosen);
    if (narrow) {
        stored = b->convert(stored, p.scalar, held);
        return seen;
    }
    return old;
}

/* [ext:gnu_library_builtins] the legacy atomics of integers and pointers, all
   full barriers */
Value Emitter::sync_builtin(const SemanticNode &n, Name name, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    handled = false;
    /* (x86's fences, MinGW-w64's intrin-impl.h: a full barrier each, as
       the C front end builds them) */
    if ((name == "__builtin_ia32_sfence" || name == "__builtin_ia32_lfence" ||
         name == "__builtin_ia32_mfence") &&
        !call_node.arguments_count()) {
        handled = true;
        b->fence();
        return {};
    }
    if (!name.starts_with("__sync_"))
        return {};
    Name what = name.from(7);
    /* (__sync_fetch_and_add_8: the size is the pointer's pointee's) */
    for (const char *suffix : {"_1", "_2", "_4", "_8", "_16"}) {
        size_t length = strlen(suffix);
        if (what.length > length &&
            !memcmp(what.text + what.length - length, suffix, length)) {
            what.length -= length;
            break;
        }
    }
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    if (what == "synchronize" && !call_node.arguments_count()) {
        handled = true;
        b->fence();
        return {};
    }
    bool add = what == "fetch_and_add" && call_node.arguments_count() == 2;
    bool subtract = what == "fetch_and_sub" && call_node.arguments_count() == 2;
    bool added = what == "add_and_fetch" && call_node.arguments_count() == 2;
    bool subtracted =
        what == "sub_and_fetch" && call_node.arguments_count() == 2;
    bool swap = what == "lock_test_and_set" && call_node.arguments_count() == 2;
    bool release = what == "lock_release" && call_node.arguments_count() == 1;
    bool whether =
        what == "bool_compare_and_swap" && call_node.arguments_count() == 3;
    bool seen =
        what == "val_compare_and_swap" && call_node.arguments_count() == 3;
    /* and, or, xor and nand: the operator, and whether the value before is
       the result */
    struct Bitwise {
        const char *before, *after;
        Binary op;
        bool invert;
    };
    static constexpr std::array<Bitwise, 4> bitwise = {
        {{.before = "fetch_and_and",
          .after = "and_and_fetch",
          .op = Binary::And,
          .invert = false},
         {.before = "fetch_and_or",
          .after = "or_and_fetch",
          .op = Binary::Or,
          .invert = false},
         {.before = "fetch_and_xor",
          .after = "xor_and_fetch",
          .op = Binary::Xor,
          .invert = false},
         {.before = "fetch_and_nand",
          .after = "nand_and_fetch",
          .op = Binary::And,
          .invert = true}}};
    /* min, max (signed) and umin, umax (unsigned): the value before is the
       result; clang's table has no form with the value after */
    bool extremum = false, larger = false, as_unsigned = false;
    if (call_node.arguments_count() == 2) {
        larger = what == "fetch_and_max" || what == "fetch_and_umax";
        as_unsigned = what == "fetch_and_umin" || what == "fetch_and_umax";
        extremum = larger || what == "fetch_and_min" || as_unsigned;
    }
    bool bits = false, bits_before = false, nand = false;
    Binary bit = Binary::And;
    for (const auto &x : bitwise)
        if ((what == x.before || what == x.after) &&
            call_node.arguments_count() == 2) {
            bits = true;
            bits_before = what == x.before;
            bit = x.op;
            nand = x.invert;
        }
    if (!(add || subtract || added || subtracted || swap || release ||
          whether || seen || bits || extremum))
        return {};
    QualifiedType held = atomic_held(items[0]);
    Scalar s = Scalar::I64;
    if (!held.unqualified() || !scalar_of(held, s) || s == Scalar::Ptr ||
        s == Scalar::Bool || ::codegen::gen::scalar_is_float(s))
        return {};
    uint32_t size = ::codegen::gen::scalar_size(s);
    handled = true;
    Value at = value(items[0]);
    if (!at)
        return {};
    Place p = {.address = at, .scalar = atomic_scalar(size), .align = size};
    if (release) {
        b->atomic_store(p,
                        b->integer(::codegen::gen::scalar_type(p.scalar), 0));
        return {};
    }
    Value first = atomic_operand(items[1], s);
    Value second;
    if (first && (whether || seen))
        second = atomic_operand(items[2], s);
    if (!first || ((whether || seen) && !second))
        return {};
    auto extended = [&](Value v) {
        if (size >= 4)
            return v;
        return b->convert(v, Scalar::I32, s);
    };
    if (swap)
        return extended(b->atomic_exchange(p, first));
    if (bits) {
        /* a compare and swap until no other write came between */
        Scalar same_size = atomic_scalar(size);
        Value operand = b->convert(first, s, same_size);
        auto narrowed = [&](Value v) {
            if (size >= 4)
                return v;
            return b->convert(v, Scalar::I32, same_size);
        };
        Place held_old = {
            .address = b->slot(size, size), .scalar = same_size, .align = size};
        b->store(held_old, narrowed(b->atomic_load(p)));
        Label again = b->label(), done = b->label();
        b->branch(again);
        b->place(again);
        Value old = b->load(held_old);
        if (size < 4)
            old = b->convert(old, same_size, Scalar::U32);
        vir::Type word_type = vir::Type::I32;
        if (size == 8)
            word_type = vir::Type::I64;
        Value made = b->binary(bit, old, operand, false, false);
        if (nand)
            made = b->binary(Binary::Xor, made, b->integer(word_type, -1),
                             false, false);
        Value seen_now = b->atomic_compare_exchange(p, old, narrowed(made));
        b->store(held_old, narrowed(seen_now));
        b->branch_if(b->compare(Compare::Eq, seen_now, old, false), done,
                     again);
        b->place(done);
        Value result = made;
        if (bits_before)
            result = old;
        if (size >= 4)
            return result;
        return b->convert(result, Scalar::I32, s);
    }
    if (extremum) {
        if (size < 4) {
            handled = false;
            return {};
        }
        Value unused;
        Scalar compared = s;
        if (as_unsigned)
            compared = atomic_scalar(size);
        return atomic_extremum(p, first, larger, compared, unused);
    }
    if (add || added || subtract || subtracted) {
        Value delta = first;
        if (subtract || subtracted)
            delta = b->negate(first);
        Value old = b->atomic_add(p, delta);
        if (add || subtract)
            return extended(old);
        Value made = b->binary(Binary::Add, old, delta, false, false);
        if (size >= 4)
            return made;
        return b->convert(made, Scalar::I32, s);
    }
    Value old = b->atomic_compare_exchange(p, first, second);
    if (seen)
        return extended(old);
    Value expected = first;
    if (size < 4)
        expected = b->convert(first, s, atomic_scalar(size));
    if (size < 4)
        expected = b->convert(expected, atomic_scalar(size), Scalar::U32);
    return b->compare(Compare::Eq, old, expected, false);
}

Value Emitter::atomic_bits(Value v, Scalar s)
{
    if (s == Scalar::Ptr)
        return b->difference(v, b->integer(vir::Type::Ptr, 0));
    if (s == Scalar::F32)
        return b->bitcast(v, vir::Type::I32);
    if (s == Scalar::F64)
        return b->bitcast(v, vir::Type::I64);
    return v;
}

Value Emitter::atomic_value(Value v, Scalar s)
{
    if (s == Scalar::Ptr)
        return b->offset(b->integer(vir::Type::Ptr, 0), v);
    if (::codegen::gen::scalar_is_float(s))
        return b->bitcast(v, ::codegen::gen::scalar_type(s));
    /* a narrow one's high bits are its type's, not the load's */
    if (::codegen::gen::scalar_size(s) < 4)
        return b->convert(v, Scalar::I32, s);
    return v;
}

Place atomic_place(Value at, Scalar s)
{
    uint32_t size = ::codegen::gen::scalar_size(s);
    Scalar raw = s;
    if (s == Scalar::F32)
        raw = Scalar::I32;
    else if (s == Scalar::F64 || s == Scalar::Ptr)
        raw = Scalar::I64;
    return {.address = at, .scalar = raw, .align = size};
}

Value Emitter::atomic_increment(const SemanticNode &n, Place &p)
{
    auto increment_node = n.as<SemanticNode::Kind::Increment>();
    QualifiedType held = record(node(increment_node.operand()).type).operand;
    Scalar s = Scalar::I64;
    if (!atomic_of(node(increment_node.operand()).type, s) ||
        s == Scalar::Bool || ::codegen::gen::scalar_is_float(s))
        return refused("an increment of this atomic");
    uint64_t step = 1;
    if (s == Scalar::Ptr)
        step = a.size_of_type(record(held).operand);
    if (!step)
        return refused("an increment of this atomic");
    Address x;
    if (!address_of(increment_node.operand(), x))
        return {};
    auto k = n.increment();
    auto by = static_cast<int64_t>(step);
    if (k == IncrementKind::PreDecrement || k == IncrementKind::PostDecrement)
        by = -by;
    Place raw = atomic_place(x.at, s);
    Value delta = b->integer(::codegen::gen::scalar_type(raw.scalar), by);
    Value old = b->atomic_add(raw, delta);
    p = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
    if (k == IncrementKind::PostIncrement || k == IncrementKind::PostDecrement)
        return atomic_value(old, s);
    return atomic_value(b->binary(Binary::Add, old, delta, false, false), s);
}

/* E1 = E2 is an atomic store; E1 += E2 and -= of integers of one width an
   atomic read-modify-write ([ext:clang_atomic]); the right operand first */
bool Emitter::atomic_assignment(const SemanticNode &n, Place &p)
{
    auto assignment_node = n.as<SemanticNode::Kind::Assignment>();
    Scalar s = Scalar::I64, right = Scalar::I64;
    auto assigned = preprocessing_op_or_punc_primary(n.operator_token());
    bool plain = assigned == PreprocessingOpOrPunc::Equal;
    /* (a narrow one is only stored: its read-modify-write is not built) */
    const Type &held = record(node(assignment_node.left()).type);
    bool narrow = plain && held.kind == Type::Kind::Atomic &&
                  scalar_of(held.operand, s) && s != Scalar::Bool;
    if ((!narrow && !atomic_of(node(assignment_node.left()).type, s)) ||
        !scalar_of(node(assignment_node.right()).type, right))
        return refuse("an assignment to this atomic");
    PreprocessingOpOrPunc base = assigned;
    Scalar computed = Scalar::I64;
    bool add = false;
    if (!plain) {
        if (!compound_operator(assigned, base) || s == Scalar::Ptr ||
            s == Scalar::Bool ||
            !scalar_of(assignment_node.computation(), computed))
            return refuse("a compound assignment to this atomic");
        /* one read-modify-write instruction; anything else a
           compare-exchange loop */
        add = (base == PreprocessingOpOrPunc::Plus ||
               base == PreprocessingOpOrPunc::Minus) &&
              !::codegen::gen::scalar_is_float(s) &&
              !::codegen::gen::scalar_is_float(computed) &&
              !::codegen::gen::scalar_is_float(right);
    }
    Value v = value(assignment_node.right());
    if (!v)
        return false;
    if (add)
        v = b->convert(v, right, s);
    else if (!plain)
        v = b->convert(v, right, computed);
    Address x;
    if (!address_of(assignment_node.left(), x))
        return false;
    p = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
    Place raw = atomic_place(x.at, s);
    if (plain) {
        b->atomic_store(raw, atomic_bits(v, s));
        return true;
    }
    if (!add)
        return atomic_update(raw, s, computed, base, v);
    if (base == PreprocessingOpOrPunc::Minus)
        v = b->negate(v);
    b->atomic_add(raw, v);
    return true;
}

/* [ext:clang_atomic] raw, holding an s, replaced by (computed)it op v until
   no other write comes between */
bool Emitter::atomic_update(const Place &raw, Scalar s, Scalar computed,
                            PreprocessingOpOrPunc op, Value v)
{
    Label again = b->label(), done = b->label();
    /* (the exchange returns a narrow one zero-extended: so is old) */
    Scalar bits = raw.scalar;
    if (bits == Scalar::I8)
        bits = Scalar::U8;
    else if (bits == Scalar::I16)
        bits = Scalar::U16;
    Place seen = {.address = b->slot(8, 8), .scalar = bits, .align = 8};
    b->store(seen, b->atomic_load(raw));
    b->branch(again);
    b->place(again);
    Value old = b->load(seen);
    Value made = arithmetic(op, b->convert(atomic_value(old, s), s, computed),
                            v, computed);
    if (!made)
        return false;
    Value desired = atomic_bits(b->convert(made, computed, s), s);
    Value found = b->atomic_compare_exchange(raw, old, desired);
    b->store(seen, found);
    b->branch_if(b->compare(Compare::Eq, found, old, false), done, again);
    b->place(done);
    return true;
}

} // namespace cplusplus::codegen::virbuild
