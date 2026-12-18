/* builtin: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

/* [ext:gnu_library_builtins] the builtins that need no operation of their
   own; handled: n is one of them (the value none for a void one) */
Value Emitter::builtin(const SemanticNode &n, TokenIndex name,
                       Optional<const Address &> into, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    if (!inlined.empty()) {
        /* the stack given back at the return: not built yet.
           (__builtin_constant_p and object_size of a parameter answer as
           in a function called: unknown) */
        OwnedBuffer spelled;
        a.token_spelling(name, spelled.get());
        Name whole = {.text = spelled.data(), .length = spelled.size()};
        if (whole.contains("alloca")) {
            handled = true;
            return refused("alloca in an always_inline function");
        }
    }
    OwnedBuffer spelled;
    a.token_spelling(name, spelled.get());
    auto is = [&](const char *text) {
        size_t length = strlen(text);
        return spelled.size() == length &&
               !memcmp(spelled.data(), text, length);
    };
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    /* (Windows x64's _setjmp is called with the frame: call()) */
    if (r.windows && (is("_setjmp") || is("setjmp"))) {
        handled = false;
        return {};
    }
    Name whole = {.text = spelled.data(), .length = spelled.size()};
    Name rest = whole;
    if (whole.starts_with("__builtin_"))
        rest = whole.from(10);
    if (r.target == vir::Target::X8664linux && rest.starts_with("cpu_")) {
        handled = true;
        return cpu_builtin(n, rest);
    }
    Value of_family = overflow_builtin(n, rest, handled);
    if (handled)
        return of_family;
    /* [ext:clang_builtin_functions] __rbit and __cls are the generic bit reversal and
       count of redundant sign bits, of the operand's width */
    Name bit_name = rest;
    if (rest.starts_with("arm_rbit"))
        bit_name = {.text = "bitreverse", .length = 10};
    else if (rest.starts_with("arm_cls"))
        bit_name = {.text = "clrsb", .length = 5};
    of_family = bit_builtin(n, bit_name, handled);
    if (handled)
        return of_family;
    of_family = atomic_builtin(n, whole, into, handled);
    if (handled)
        return of_family;
    of_family = sync_builtin(n, whole, handled);
    if (handled)
        return of_family;
    of_family = floating_builtin(n, rest, handled);
    if (handled)
        return of_family;
    of_family = wide_count(n, rest, handled);
    if (handled)
        return of_family;
    of_family = target_builtin(n, rest, handled);
    if (handled)
        return of_family;
    handled = true;
    /* [ext:gnu_va_arg] the list is the argument's object, or, of an array
       type (x86-64's), the pointer it decays to */
    const bool starts = is("__builtin_va_start") ||
                        is("__builtin_stdarg_start") ||
                        is("__builtin_c23_va_start");
    if (starts || is("__builtin_va_end")) {
        if (!call_node.arguments_count())
            return {};
        Value list = va_list_address(items[0]);
        if (list && starts)
            b->start_list(list);
        return {};
    }
    if (is("__builtin_va_copy") && call_node.arguments_count() == 2) {
        uint64_t size = 32;
        if (r.windows || r.target == vir::Target::A64Darwin)
            size = 8;
        else if (r.target == vir::Target::X8664linux)
            size = 24;
        Value to = va_list_address(items[0]);
        if (!to)
            return {};
        Value from = va_list_address(items[1]);
        if (from)
            b->copy(to, 8, from, 8, size);
        return {};
    }
    /* [ext:clang_builtin_functions]; the result an int */
    vir::Op bit = vir::Op::Trap;
    bool defined_of_zero = false;
    /* (arm64's clz is defined of zero: the width) */
    defined_of_zero = is("__builtin_arm_clz") || is("__builtin_arm_clz64");
    if (is("__builtin_clz") || is("__builtin_clzl") || is("__builtin_clzll") ||
        defined_of_zero)
        bit = vir::Op::Clz;
    else if (is("__builtin_ctz") || is("__builtin_ctzl") ||
             is("__builtin_ctzll"))
        bit = vir::Op::Ctz;
    else if (is("__builtin_popcount") || is("__builtin_popcountl") ||
             is("__builtin_popcountll"))
        bit = vir::Op::Popcnt;
    else if (is("__builtin_bswap32") || is("__builtin_bswap64"))
        bit = vir::Op::Bswap;
    if (bit != vir::Op::Trap && call_node.arguments_count() == 1) {
        Scalar from = Scalar::I64, to = Scalar::I64;
        if (scalar_of(node(items[0]).type, from) && scalar_of(n.type, to)) {
            Value v = value(items[0]);
            if (!v)
                return {};
            Value made;
            if (bit == vir::Op::Popcnt)
                made = population(v);
            else if (bit == vir::Op::Bswap || defined_of_zero)
                made = b->bits(bit, v);
            else /* (undefined of zero) */
                made = b->bits(bit, v, vir::VirInsnFlagNz);
            if (bit == vir::Op::Bswap)
                return made;
            return b->convert(made, from, to);
        }
    }
    /* a signal fence orders against a handler on the same thread only (a
       compiler barrier); the full fence it is built as is stronger */
    if (is("__c11_atomic_thread_fence") || is("__atomic_thread_fence") ||
        is("__c11_atomic_signal_fence") || is("__atomic_signal_fence")) {
        if (call_node.arguments_count() == 1 && discard(items[0]))
            b->fence();
        return {};
    }
    /* [ext:clang_atomic] the memory order is evaluated; every access is
       sequentially consistent */
    /* [ext:clang_builtin_functions] __sync_swap (p, v) and its sized forms:
       an exchange with no memory order, sequentially consistent */
    if (whole.starts_with("__sync_swap") && call_node.arguments_count() == 2) {
        Scalar held = Scalar::I64;
        if (scalar_of(atomic_held(items[0]), held) &&
            !::codegen::gen::scalar_is_float(held) && held != Scalar::Ptr &&
            held != Scalar::Bool) {
            Value at = value(items[0]);
            if (!at)
                return {};
            Value operand = atomic_operand(items[1], held);
            if (!operand)
                return {};
            uint32_t width = ::codegen::gen::scalar_size(held);
            Place p = {.address = at, .scalar = held, .align = width};
            Value old = b->atomic_exchange(p, operand);
            if (width >= 4)
                return old;
            return b->convert(old, Scalar::I32, held);
        }
    }
    /* [ext:clang_atomic] __atomic_fetch_min and _max give the value before,
       __atomic_min_fetch and _max_fetch the one stored; the memory order is
       evaluated, every access is sequentially consistent (words of 4 and 8
       bytes) */
    {
        const bool after = is("__atomic_min_fetch") || is("__atomic_max_fetch");
        const bool larger = is("__atomic_fetch_max") ||
                            is("__atomic_max_fetch") ||
                            is("__c11_atomic_fetch_max");
        if ((after || larger || is("__atomic_fetch_min") ||
             is("__c11_atomic_fetch_min")) &&
            call_node.arguments_count() == 3) {
            Scalar held = Scalar::I64;
            if (scalar_of(atomic_held(items[0]), held) &&
                !::codegen::gen::scalar_is_float(held) && held != Scalar::Ptr &&
                held != Scalar::Bool) {
                Value at = value(items[0]);
                if (!at)
                    return {};
                Value operand = atomic_operand(items[1], held);
                if (!operand || !discard(items[2]))
                    return {};
                uint32_t width = ::codegen::gen::scalar_size(held);
                Place word = {.address = at,
                              .scalar = atomic_scalar(width),
                              .align = width};
                Value stored;
                Value old =
                    atomic_extremum(word, operand, larger, held, stored);
                if (after)
                    return stored;
                return old;
            }
        }
    }
    /* [ext:gnu_library_builtins] a flag is a byte: test_and_set exchanges 1
       into it and gives whether it was set, clear stores 0; the memory order
       is evaluated, every access is sequentially consistent */
    if ((is("__atomic_test_and_set") || is("__atomic_clear")) &&
        call_node.arguments_count() == 2) {
        const bool set = is("__atomic_test_and_set");
        Value at = value(items[0]);
        if (!at)
            return {};
        if (!discard(items[1]))
            return {};
        Place flag = {.address = at, .scalar = Scalar::U8, .align = 1};
        int64_t stored = 0;
        if (set)
            stored = 1;
        Value byte = b->convert(b->integer(vir::Type::I32, stored), Scalar::I32,
                                Scalar::U8);
        if (!set) {
            b->atomic_store(flag, byte);
            return {};
        }
        Value old =
            b->convert(b->atomic_exchange(flag, byte), Scalar::I32, Scalar::U8);
        Scalar to = Scalar::Bool;
        if (!scalar_of(n.type, to))
            return {};
        Value was_set =
            b->compare(Compare::Ne, old, b->integer(vir::Type::I32, 0), false);
        return b->convert(was_set, Scalar::Bool, to);
    }
    bool load = is("__atomic_load_n") || is("__c11_atomic_load");
    bool store = is("__atomic_store_n") || is("__c11_atomic_store");
    bool swap = is("__atomic_exchange_n") || is("__c11_atomic_exchange");
    bool add = is("__atomic_fetch_add") || is("__c11_atomic_fetch_add") ||
               is("__atomic_add_fetch");
    if (load || store || swap || add) {
        uint32_t values = 2;
        if (load)
            values = 1;
        Scalar s_value = Scalar::I64;
        if (call_node.arguments_count() == values + 1 &&
            scalar_of(atomic_held(items[0]), s_value) &&
            !::codegen::gen::scalar_is_float(s_value) &&
            s_value != Scalar::Ptr) {
            Value at = value(items[0]);
            if (!at)
                return {};
            Value operand;
            if (!load) {
                operand = atomic_operand(items[1], s_value);
                if (!operand)
                    return {};
                if (s_value == Scalar::Bool)
                    operand = b->convert(operand, s_value, Scalar::U8);
            }
            if (!discard(items[values]))
                return {};
            uint32_t size = ::codegen::gen::scalar_size(s_value);
            Scalar held_as = s_value;
            if (s_value == Scalar::Bool)
                held_as = Scalar::U8;
            Place p = {.address = at, .scalar = held_as, .align = size};
            /* (SPEC-vir.md: a narrow atomic gives its bytes zero-extended) */
            auto extended = [&](Value v) {
                if (size >= 4)
                    return v;
                return b->convert(v, Scalar::I32, s_value);
            };
            if (load)
                return extended(b->atomic_load(p));
            if (store) {
                b->atomic_store(p, operand);
                return {};
            }
            if (swap)
                return extended(b->atomic_exchange(p, operand));
            Value old = b->atomic_add(p, operand);
            if (!is("__atomic_add_fetch"))
                return extended(old);
            return extended(b->binary(::codegen::gen::Binary::Add, old, operand,
                                      false, false));
        }
    }
    /* (verbose_trap's operands are string literals) */
    if (is("__builtin_trap") || is("__builtin_unreachable") ||
        is("__builtin_verbose_trap")) {
        b->trap();
        return {};
    }
    /* [ext:gnu_library_builtins] a return address needs no decoding on
       arm64 and x86-64: the pointer itself */
    if (is("__builtin_extract_return_addr") && call_node.arguments_count() == 1)
        return value(items[0]);
    /* FLT_ROUNDS from FPCR.RMode, as clang: (fpcr + (1 << 22)) >> 22 & 3
       (arm64; the C walker refuses it on x86-64 too) */
    if (is("__builtin_flt_rounds") && !call_node.arguments_count() &&
        (r.target == vir::Target::A64Linux ||
         r.target == vir::Target::A64Darwin)) {
        Value fpcr = b->fp_control();
        Value biased =
            b->binary(::codegen::gen::Binary::Add, fpcr,
                      b->integer(vir::Type::I64, 1 << 22), false, false);
        Value mode = b->binary(::codegen::gen::Binary::Shr, biased,
                               b->integer(vir::Type::I64, 22), false, false);
        Value narrow = b->convert(mode, Scalar::I64, Scalar::I32);
        return b->binary(::codegen::gen::Binary::And, narrow,
                         b->integer(vir::Type::I32, 3), false, false);
    }
    /* [ext:clang_builtin_functions] the SSE4.2 crc32 instruction: the accumulator updated
       with the low 1, 2, 4 or 8 bytes of the data (a CRC32C) */
    if (r.target == vir::Target::X8664linux &&
        call_node.arguments_count() == 2 &&
        (is("__builtin_ia32_crc32qi") || is("__builtin_ia32_crc32hi") ||
         is("__builtin_ia32_crc32si") || is("__builtin_ia32_crc32di"))) {
        /* (the instruction needs sse4.2: clang refuses the call without it) */
        if (!r.unit.function_has_x86_feature({.index = r.symbol}, "sse4.2"))
            return refused("a crc32 builtin in a function without the "
                           "sse4.2 target feature");
        uint32_t width_log2 = 0;
        if (is("__builtin_ia32_crc32hi"))
            width_log2 = 1;
        else if (is("__builtin_ia32_crc32si"))
            width_log2 = 2;
        else if (is("__builtin_ia32_crc32di"))
            width_log2 = 3;
        Scalar result = Scalar::U32;
        if (!scalar_of(n.type, result))
            return {};
        Value seed = value(items[0]);
        Value data = value(items[1]);
        if (!seed || !data)
            return {};
        Scalar seed_type = Scalar::U32, data_type = Scalar::U32;
        if (!scalar_of(node(items[0]).type, seed_type) ||
            !scalar_of(node(items[1]).type, data_type))
            return {};
        Value wide_seed = b->convert(seed, seed_type, Scalar::U64);
        Value wide_data = b->convert(data, data_type, Scalar::U64);
        Value updated = b->crc32c(wide_seed, wide_data, width_log2);
        return b->convert(updated, Scalar::U64, result);
    }
    /* [ext:clang_builtin_functions] brk #imm of a 16-bit constant */
    if (is("__builtin_arm_trap") && call_node.arguments_count() == 1 &&
        node(items[0]).evaluation == Constness::Constant &&
        node(items[0]).value <= 0xffff &&
        (r.target == vir::Target::A64Linux ||
         r.target == vir::Target::A64Darwin)) {
        b->debugtrap(static_cast<uint32_t>(node(items[0]).value));
        return {};
    }
    /* (the C walker's immediate: arm64's brk #0xf000, ignored on x86-64) */
    if (is("__builtin_debugtrap") && call_node.arguments_count() == 0) {
        b->debugtrap(0xf000);
        return {};
    }
    /* arm64's hints and barriers: the instruction's word, a barrier's CRm
       (its constant operand) in bits 8-11, as the C walker does */
    struct HintBuiltin {
        const char *name;
        uint32_t word;
        bool barrier;
    };
    static constexpr std::array<HintBuiltin, 10> hint_builtins = {
        {{.name = "__builtin_arm_nop", .word = 0xd503201f, .barrier = false},
         {.name = "__builtin_arm_yield", .word = 0xd503203f, .barrier = false},
         {.name = "__builtin_arm_wfe", .word = 0xd503205f, .barrier = false},
         {.name = "__builtin_arm_wfi", .word = 0xd503207f, .barrier = false},
         {.name = "__builtin_arm_sev", .word = 0xd503209f, .barrier = false},
         {.name = "__builtin_arm_sevl", .word = 0xd50320bf, .barrier = false},
         {.name = "__builtin_arm_clrex", .word = 0xd5033f5f, .barrier = false},
         {.name = "__builtin_arm_isb", .word = 0xd50330df, .barrier = true},
         {.name = "__builtin_arm_dmb", .word = 0xd50330bf, .barrier = true},
         {.name = "__builtin_arm_dsb", .word = 0xd503309f, .barrier = true}}};
    for (const HintBuiltin &h : hint_builtins) {
        if (!is(h.name))
            continue;
        uint32_t word = h.word;
        if (h.barrier) {
            /* (the option is a constant of 4 bits: clang refuses the rest,
               which would otherwise be masked to another barrier) */
            if (call_node.arguments_count() != 1 ||
                node(items[0]).evaluation != Constness::Constant ||
                node(items[0]).value > 15)
                break;
            word |= static_cast<uint32_t>(node(items[0]).value) << 8;
        } else if (call_node.arguments_count() != 0) {
            break;
        }
        b->hint(word);
        return {};
    }
    /* a query of the program text, its operands unevaluated: the value the
       analysis found */
    Scalar s = Scalar::I64;
    /* [ext:gnu_library_builtins] the class of the operand's type, which is not
       evaluated: the analysis folds it where a constant is asked for, not
       in a function body */
    if (is("__builtin_classify_type") && scalar_of(n.type, s)) {
        ConstantValue folded;
        if (a.evaluate_classify_type_builtin(n, folded) == Constness::Constant)
            return constant(s, static_cast<uint64_t>(folded.integer));
    }
    if ((is("__builtin_constant_p") || is("__builtin_is_constant_evaluated") ||
         is("__builtin_classify_type") || is("__atomic_always_lock_free") ||
         is("__builtin_object_size") || is("__builtin_huge_valf") ||
         is("__builtin_inff") || is("__builtin_nanf") ||
         is("__builtin_nansf")) &&
        n.evaluation == Constness::Constant && scalar_of(n.type, s))
        return constant(s, n.value);
    /* (a size the analysis knows and no particular object: lock-free to 8
       bytes, a power of two) */
    if ((is("__atomic_always_lock_free") || is("__atomic_is_lock_free")) &&
        call_node.arguments_count() == 2 &&
        node(items[0]).evaluation == Constness::Constant &&
        node(items[1]).evaluation == Constness::Constant &&
        !node(items[1]).value && node(items[0]).value <= 8 &&
        std::has_single_bit(node(items[0]).value) && scalar_of(n.type, s))
        return constant(s, 1);
    /* [ext:gnu_library_builtins]: an evaluation that is not manifestly
       constant is false */
    if (is("__builtin_is_constant_evaluated") && scalar_of(n.type, s))
        return constant(s, 0);
    /* [ext:clang_builtin_functions] the number of one bits, modulo 2 */
    if ((is("__builtin_parity") || is("__builtin_parityl") ||
         is("__builtin_parityll")) &&
        call_node.arguments_count() == 1) {
        Scalar from = Scalar::I64, to = Scalar::I64;
        if (scalar_of(node(items[0]).type, from) && scalar_of(n.type, to)) {
            Value v = value(items[0]);
            if (!v)
                return {};
            Value ones = b->convert(population(v), from, Scalar::I32);
            Value odd = b->binary(::codegen::gen::Binary::And, ones,
                                  b->integer(vir::Type::I32, 1), false, false);
            return b->convert(odd, Scalar::I32, to);
        }
    }
    /* [ext:clang_builtin_functions] __builtin_isfpclass (x, mask) of a float
       or a double: the bits tested as the classes of the mask (LLVM's
       fpclass: 1 signaling NaN, 2 quiet NaN, 4 -inf, 8 -normal, 16
       -subnormal, 32 -zero, 64 +zero, 128 +subnormal, 256 +normal, 512
       +inf) */
    if (is("__builtin_isfpclass") && call_node.arguments_count() == 2 &&
        node(items[1]).evaluation == Constness::Constant) {
        Scalar from = Scalar::F64, to = Scalar::I32;
        if (scalar_of(node(items[0]).type, from) &&
            (from == Scalar::F32 || from == Scalar::F64) &&
            scalar_of(n.type, to)) {
            const auto mask = static_cast<uint64_t>(node(items[1]).value);
            Value operand = value(items[0]);
            if (!operand)
                return {};
            const bool single = from == Scalar::F32;
            vir::Type int_type = vir::Type::I64;
            uint64_t sign_bit = uint64_t{1} << 63,
                     exponent = 0x7ff0000000000000;
            uint64_t quiet = uint64_t{1} << 51, smallest = uint64_t{1} << 52;
            if (single) {
                int_type = vir::Type::I32;
                sign_bit = uint64_t{1} << 31;
                exponent = 0x7f800000;
                quiet = uint64_t{1} << 22;
                smallest = uint64_t{1} << 23;
            }
            auto constant_word = [&](uint64_t v) {
                return b->integer(int_type, static_cast<int64_t>(v));
            };
            auto test = [&](Compare c, Value left, uint64_t right) {
                return b->convert(
                    b->compare(c, left, constant_word(right), false),
                    Scalar::Bool, Scalar::I32);
            };
            auto both = [&](Value first, Value second) {
                return b->binary(::codegen::gen::Binary::And, first, second,
                                 false, false);
            };
            Value pattern = b->bitcast(operand, int_type);
            Value magnitude =
                b->binary(::codegen::gen::Binary::And, pattern,
                          constant_word(sign_bit - 1), false, false);
            Value negative =
                test(Compare::Ne,
                     b->binary(::codegen::gen::Binary::And, pattern,
                               constant_word(sign_bit), false, false),
                     0);
            Value positive =
                b->binary(::codegen::gen::Binary::Xor, negative,
                          b->integer(vir::Type::I32, 1), false, false);
            Value nan = test(Compare::Gt, magnitude, exponent);
            Value quiet_set =
                test(Compare::Ne,
                     b->binary(::codegen::gen::Binary::And, magnitude,
                               constant_word(quiet), false, false),
                     0);
            Value quiet_clear =
                b->binary(::codegen::gen::Binary::Xor, quiet_set,
                          b->integer(vir::Type::I32, 1), false, false);
            Value infinite = test(Compare::Eq, magnitude, exponent);
            Value zero = test(Compare::Eq, magnitude, 0);
            Value subnormal = both(test(Compare::Lt, magnitude, smallest),
                                   test(Compare::Ne, magnitude, 0));
            Value normal = both(test(Compare::Ge, magnitude, smallest),
                                test(Compare::Lt, magnitude, exponent));
            struct Class {
                uint64_t bit = 0;
                Value tested;
            };
            const std::array<Class, 10> classes = {
                {{.bit = 1, .tested = both(nan, quiet_clear)},
                 {.bit = 2, .tested = both(nan, quiet_set)},
                 {.bit = 4, .tested = both(infinite, negative)},
                 {.bit = 8, .tested = both(normal, negative)},
                 {.bit = 16, .tested = both(subnormal, negative)},
                 {.bit = 32, .tested = both(zero, negative)},
                 {.bit = 64, .tested = both(zero, positive)},
                 {.bit = 128, .tested = both(subnormal, positive)},
                 {.bit = 256, .tested = both(normal, positive)},
                 {.bit = 512, .tested = both(infinite, positive)}}};
            Value made = b->integer(vir::Type::I32, 0);
            for (const Class &c : classes)
                if (mask & c.bit)
                    made = b->binary(::codegen::gen::Binary::Or, made, c.tested,
                                     false, false);
            return b->convert(made, Scalar::I32, to);
        }
    }
    /* [ext:gnu_library_builtins] a NaN is unequal to itself */
    static constexpr std::array<std::pair<const char *, WideClass>, 7>
        wide_classes = {{{"__builtin_iszero", WideClass::Zero},
                         {"__builtin_issubnormal", WideClass::Subnormal},
                         {"__builtin_isnormal", WideClass::Normal},
                         {"__builtin_isnan", WideClass::Nan},
                         {"__builtin_isinf", WideClass::Infinite},
                         {"__builtin_isfinite", WideClass::Finite},
                         {"__builtin_signbit", WideClass::Negative}}};
    for (const auto &[spelling, test_for] : wide_classes)
        if (is(spelling) && call_node.arguments_count() == 1) {
            bool of_wide = false;
            Value v = wide_class_test(n, test_for, of_wide);
            if (of_wide)
                return v;
        }
    if (is("__builtin_isnan") && call_node.arguments_count() == 1) {
        Scalar from = Scalar::F64, to = Scalar::I32;
        if (scalar_of(node(items[0]).type, from) &&
            ::codegen::gen::scalar_is_float(from) && scalar_of(n.type, to)) {
            Value v = value(items[0]);
            if (!v)
                return {};
            return b->convert(b->compare(Compare::Ne, v, v, false),
                              Scalar::Bool, to);
        }
    }
    /* [ext:clang_builtin_functions] the bits rotated, the count taken
       modulo the width */
    bool left = rest.starts_with("rotateleft");
    bool right = rest.starts_with("rotateright");
    if ((left || right) && call_node.arguments_count() == 2) {
        Scalar from = Scalar::U32, by = Scalar::U32;
        if (scalar_of(node(items[0]).type, from) &&
            scalar_of(node(items[1]).type, by)) {
            Value v = value(items[0]);
            if (!v)
                return {};
            Value amount = value(items[1]);
            if (!amount)
                return {};
            amount = b->convert(amount, by, from);
            vir::Type t = ::codegen::gen::scalar_type(from);
            Value mask = b->integer(
                t, int64_t{::codegen::gen::scalar_size(from)} * 8 - 1);
            Value back = b->binary(::codegen::gen::Binary::Sub,
                                   b->integer(t, 0), amount, false, false);
            Value forward = b->binary(::codegen::gen::Binary::And, amount, mask,
                                      false, false);
            back = b->binary(::codegen::gen::Binary::And, back, mask, false,
                             false);
            if (right) {
                Value held = forward;
                forward = back;
                back = held;
            }
            Value first_operand_13761 = op(Binary::Shl, v, forward);
            Value second_operand_13761 = op(Binary::Shr, v, back);
            Value turned =
                op(Binary::Or, first_operand_13761, second_operand_13761);
            if (::codegen::gen::scalar_size(from) < 4)
                return b->convert(turned, Scalar::I32, from);
            return turned;
        }
    }
    /* [expr.prim]: a hint, which this builder has no use for (its operands
       are not evaluated, as clang's of one with side effects) */
    if (is("__builtin_assume"))
        return {};
    /* [ext:clang_builtin_functions] hints: the arguments are evaluated */
    bool signal_fence = is("__c11_atomic_signal_fence");
    if (signal_fence || is("__builtin_assume_separate_storage") ||
        is("__builtin_assume_dereferenceable") || is("__builtin_prefetch")) {
        for (uint32_t i = 0; i < call_node.arguments_count(); i++)
            if (!discard(items[i]))
                return {};
        /* (a signal fence keeps the compiler's order: VIR's only barrier
           is the full one) */
        if (signal_fence)
            b->fence();
        return {};
    }
    /* [ext:gnu_library_builtins] a query the analysis did not decide: its
       operand is not evaluated and the answer is no, as clang's at -O0 */
    if (is("__builtin_constant_p") && n.evaluation != Constness::Constant &&
        scalar_of(n.type, s))
        return constant(s, 0);
    if ((is("__builtin_inff") || is("__builtin_huge_valf")) &&
        !call_node.arguments_count())
        return b->floating(vir::Type::F32, positive_infinity);
    /* (infl and huge_vall where long double is double) */
    if ((is("__builtin_inf") || is("__builtin_huge_val") ||
         ((is("__builtin_infl") || is("__builtin_huge_vall")) &&
          scalar_of(n.type, s))) &&
        !call_node.arguments_count())
        return b->floating(vir::Type::F64, positive_infinity);
    /* [ext:gnu_library_builtins] the classifications, by ordered
       comparisons */
    bool infinite = is("__builtin_isinf"), finite = is("__builtin_isfinite");
    bool zero_test = is("__builtin_iszero");
    if ((infinite || finite || zero_test) && call_node.arguments_count() == 1) {
        Scalar from = Scalar::F64, to = Scalar::I32;
        if (scalar_of(node(items[0]).type, from) &&
            ::codegen::gen::scalar_is_float(from) && scalar_of(n.type, to)) {
            Value v = value(items[0]);
            if (!v)
                return {};
            vir::Type t = ::codegen::gen::scalar_type(from);
            if (zero_test)
                return b->convert(
                    b->compare(Compare::Eq, v, b->floating(t, 0), false),
                    Scalar::I32, to);
            Value high = b->floating(t, positive_infinity);
            Value low = b->floating(t, -positive_infinity);
            Value test;
            if (infinite) {
                Value at_high = b->compare(Compare::Eq, v, high, false);
                Value at_low = b->compare(Compare::Eq, v, low, false);
                test = op(Binary::Or, at_high, at_low);
            } else {
                Value under_high = b->compare(Compare::Lt, v, high, false);
                Value over_low = b->compare(Compare::Gt, v, low, false);
                test = op(Binary::And, under_high, over_low);
            }
            return b->convert(test, Scalar::I32, to);
        }
    }
    /* [ext:gnu_library_builtins] fpclassify(nan, infinite, normal,
       subnormal, zero, x): the five values first, then the one whose class
       test (mutually exclusive, ordered comparisons) is true: each test's
       0 or 1 times its value, summed */
    if (is("__builtin_fpclassify") && call_node.arguments_count() == 6) {
        Scalar from = Scalar::F64, to = Scalar::I32;
        const Wide wide = wide_kind(node(items[5]).type);
        if ((wide == Wide::Quad || wide == Wide::X87) &&
            scalar_of(n.type, to)) {
            std::array<Value, 5> answers;
            for (size_t i = 0; i < answers.size(); i++) {
                answers[i] = value(items[i]);
                if (!answers[i])
                    return {};
            }
            Address x;
            if (!wide_operand(items[5], x))
                return {};
            const std::array<WideClass, 5> classes = {
                WideClass::Nan, WideClass::Infinite, WideClass::Normal,
                WideClass::Subnormal, WideClass::Zero};
            Value sum = b->integer(vir::Type::I32, 0);
            for (size_t i = 0; i < classes.size(); i++)
                sum = op(Binary::Add, sum,
                         op(Binary::Mul,
                            wide_class_of(x, wide, classes[i], Scalar::I32),
                            answers[i]));
            return b->convert(sum, Scalar::I32, to);
        }
        if (scalar_of(node(items[5]).type, from) &&
            (from == Scalar::F32 || from == Scalar::F64) &&
            scalar_of(n.type, to)) {
            std::array<Value, 5> answers;
            for (size_t i = 0; i < answers.size(); i++) {
                answers[i] = value(items[i]);
                if (!answers[i])
                    return {};
            }
            Value v = value(items[5]);
            if (!v)
                return {};
            vir::Type t = ::codegen::gen::scalar_type(from);
            double smallest = 0x1p-1022;
            if (from == Scalar::F32)
                smallest = 0x1p-126;
            Value high = b->floating(t, positive_infinity);
            Value low = b->floating(t, -positive_infinity);
            Value origin = b->floating(t, 0);
            Value up = b->floating(t, smallest);
            Value down = b->floating(t, -smallest);
            Value is_nan = b->compare(Compare::Ne, v, v, false);
            Value at_infinity =
                op(Binary::Or, b->compare(Compare::Eq, v, high, false),
                   b->compare(Compare::Eq, v, low, false));
            Value is_zero = b->compare(Compare::Eq, v, origin, false);
            Value normal =
                op(Binary::Or,
                   op(Binary::And, b->compare(Compare::Ge, v, up, false),
                      b->compare(Compare::Lt, v, high, false)),
                   op(Binary::And, b->compare(Compare::Le, v, down, false),
                      b->compare(Compare::Gt, v, low, false)));
            Value subnormal =
                op(Binary::Or,
                   op(Binary::And, b->compare(Compare::Gt, v, origin, false),
                      b->compare(Compare::Lt, v, up, false)),
                   op(Binary::And, b->compare(Compare::Lt, v, origin, false),
                      b->compare(Compare::Gt, v, down, false)));
            const std::array<Value, 5> tests = {is_nan, at_infinity, normal,
                                                subnormal, is_zero};
            Value sum = b->integer(vir::Type::I32, 0);
            for (size_t i = 0; i < tests.size(); i++) {
                Value flag = b->convert(tests[i], Scalar::Bool, Scalar::I32);
                sum = op(Binary::Add, sum, op(Binary::Mul, flag, answers[i]));
            }
            return b->convert(sum, Scalar::I32, to);
        }
    }
    if (is("__builtin_assume_aligned") && (call_node.arguments_count() == 2 ||
                                           call_node.arguments_count() == 3)) {
        Value v = value(items[0]);
        for (uint32_t i = 1; v && i < call_node.arguments_count(); i++)
            if (!discard(items[i]))
                return {};
        return v;
    }
    /* [ext:gnu_library_builtins] the stack frame's */
    if ((is("__builtin_alloca") || is("__builtin_alloca_uninitialized")) &&
        call_node.arguments_count() == 1) {
        Scalar from = Scalar::U64;
        if (scalar_of(node(items[0]).type, from)) {
            Value size = value(items[0]);
            if (!size)
                return {};
            return b->stack_allocate(b->convert(size, from, Scalar::I64));
        }
    }
    /* [ext:gnu_library_builtins] FLT_ROUNDS: arm64's FPCR.RMode plus one,
       mod 4; x86-64's x87 control word's RC (nearest, down, up, zero) as 1, 3, 2, 0,
       as clang reads it */
    if (is("__builtin_flt_rounds") && !call_node.arguments_count() &&
        scalar_of(n.type, s)) {
        using ::codegen::gen::Binary;
        Value mode;
        if (r.target == vir::Target::X8664linux) {
            Value csr;
            if (!x86_instruction(n, Name{.text = "__vcc_fnstcw", .length = 12},
                                 csr))
                return refused("a rounding mode");
            Value rc = b->binary(Binary::And,
                                 b->binary(Binary::Shr, csr,
                                           b->integer(vir::Type::I32, 10),
                                           false, false),
                                 b->integer(vir::Type::I32, 3), false, false);
            Value table = b->integer(vir::Type::I32, 0x2d);
            mode = b->binary(Binary::And,
                             b->binary(Binary::Shr, table,
                                       b->binary(Binary::Shl, rc,
                                                 b->integer(vir::Type::I32, 1),
                                                 false, false),
                                       false, false),
                             b->integer(vir::Type::I32, 3), false, false);
        } else {
            Value x = b->binary(Binary::Add, b->fp_control(),
                                b->integer(vir::Type::I64, int64_t{1} << 22),
                                false, false);
            x = b->binary(Binary::Shr, x, b->integer(vir::Type::I64, 22), false,
                          false);
            mode =
                b->binary(Binary::And, b->convert(x, Scalar::I64, Scalar::I32),
                          b->integer(vir::Type::I32, 3), false, false);
        }
        return b->convert(mode, Scalar::I32, s);
    }
    /* (a size the analysis knows: lock-free to 8 bytes, a power of two) */
    if (is("__c11_atomic_is_lock_free") && call_node.arguments_count() == 1 &&
        node(items[0]).evaluation == Constness::Constant &&
        node(items[0]).value <= 8 &&
        std::has_single_bit(node(items[0]).value) && scalar_of(n.type, s))
        return constant(s, 1);
    /* the stack pointer, after the prologue (as clang) */
    if (is("__builtin_stack_address") && !call_node.arguments_count())
        return b->stack_save();
    bool frame = is("__builtin_frame_address");
    if ((frame || is("__builtin_return_address")) &&
        call_node.arguments_count() == 1 &&
        node(items[0]).evaluation == Constness::Constant) {
        auto level = static_cast<uint32_t>(node(items[0]).value);
        if (frame)
            return b->frame_address(level);
        return b->return_address(level);
    }
    /* [ext:gnu_library_builtins] the first two exception registers are
       DWARF's 0 and 1 on both targets */
    if (is("__builtin_eh_return_data_regno") &&
        call_node.arguments_count() == 1 &&
        node(items[0]).evaluation == Constness::Constant &&
        node(items[0]).value < 2 && scalar_of(n.type, s))
        return constant(s, node(items[0]).value);
    /* [ext:gnu_library_builtins] normal and subnormal values by ordered
       comparisons with the least normal one */
    bool normal = is("__builtin_isnormal");
    if ((normal || is("__builtin_issubnormal")) &&
        call_node.arguments_count() == 1) {
        Scalar from = Scalar::F64, to = Scalar::I32;
        if (scalar_of(node(items[0]).type, from) &&
            ::codegen::gen::scalar_is_float(from) && scalar_of(n.type, to)) {
            Value v = value(items[0]);
            if (!v)
                return {};
            vir::Type t = ::codegen::gen::scalar_type(from);
            double least = std::numeric_limits<double>::min();
            if (from == Scalar::F32)
                least = std::numeric_limits<float>::min();
            Value low = b->floating(t, least),
                  negative = b->floating(t, -least);
            Value test;
            if (normal) {
                Value high = b->floating(t, positive_infinity);
                Value bottom = b->floating(t, -positive_infinity);
                Value first_operand_13885 =
                    b->compare(Compare::Ge, v, low, false);
                Value second_operand_13885 =
                    b->compare(Compare::Lt, v, high, false);
                Value above =
                    op(Binary::And, first_operand_13885, second_operand_13885);
                Value first_operand_13889 =
                    b->compare(Compare::Le, v, negative, false);
                Value second_operand_13889 =
                    b->compare(Compare::Gt, v, bottom, false);
                Value below =
                    op(Binary::And, first_operand_13889, second_operand_13889);
                test = op(Binary::Or, above, below);
            } else {
                Value zero = b->floating(t, 0);
                Value first_operand_13896 =
                    b->compare(Compare::Lt, v, zero, false);
                Value second_operand_13896 =
                    b->compare(Compare::Gt, v, zero, false);
                Value nonzero =
                    op(Binary::Or, first_operand_13896, second_operand_13896);
                Value first_operand_13900 =
                    b->compare(Compare::Lt, v, low, false);
                Value second_operand_13900 =
                    b->compare(Compare::Gt, v, negative, false);
                Value small =
                    op(Binary::And, first_operand_13900, second_operand_13900);
                test = op(Binary::And, nonzero, small);
            }
            return b->convert(test, Scalar::I32, to);
        }
    }
    /* [ext:gnu_library_builtins] the sign bit */
    if ((is("__builtin_signbit") || is("__builtin_signbitf")) &&
        call_node.arguments_count() == 1) {
        Scalar from = Scalar::F64, to = Scalar::I32;
        if (scalar_of(node(items[0]).type, from) &&
            ::codegen::gen::scalar_is_float(from) && scalar_of(n.type, to)) {
            Value v = value(items[0]);
            if (!v)
                return {};
            vir::Type t = vir::Type::I64;
            if (from == Scalar::F32)
                t = vir::Type::I32;
            Value negative = b->compare(Compare::Lt, b->bitcast(v, t),
                                        b->integer(t, 0), true);
            return b->convert(negative, Scalar::Bool, to);
        }
    }
    /* [ext:gnu_library_builtins] comparisons false of an unordered pair */
    bool less = is("__builtin_isless"), greater = is("__builtin_isgreater");
    bool less_equal = is("__builtin_islessequal");
    bool greater_equal = is("__builtin_isgreaterequal");
    bool apart = is("__builtin_islessgreater");
    if ((less || greater || less_equal || greater_equal || apart) &&
        call_node.arguments_count() == 2) {
        Scalar first = Scalar::F64, second = Scalar::F64, to = Scalar::I32;
        if (scalar_of(node(items[0]).type, first) &&
            scalar_of(node(items[1]).type, second) &&
            ::codegen::gen::scalar_is_float(first) &&
            ::codegen::gen::scalar_is_float(second) && scalar_of(n.type, to)) {
            Value x = value(items[0]);
            if (!x)
                return {};
            Value y = value(items[1]);
            if (!y)
                return {};
            if (first == Scalar::F32 && second == Scalar::F64)
                x = b->convert(x, first, second);
            else if (first == Scalar::F64 && second == Scalar::F32)
                y = b->convert(y, second, first);
            else if (first != second)
                return refused("a comparison of these floating types");
            Compare c = Compare::Lt;
            if (greater)
                c = Compare::Gt;
            else if (less_equal)
                c = Compare::Le;
            else if (greater_equal)
                c = Compare::Ge;
            Value test = b->compare(c, x, y, false);
            if (apart)
                test =
                    op(Binary::Or, test, b->compare(Compare::Gt, x, y, false));
            return b->convert(test, Scalar::Bool, to);
        }
    }
    /* [ext:clang_builtin_functions] the pointer at the object's start
       (neither target signs it) */
    if (is("__builtin_get_vtable_pointer") &&
        call_node.arguments_count() == 1) {
        Value object = value(items[0]);
        if (!object)
            return {};
        return b->load({.address = object, .scalar = Scalar::Ptr, .align = 8});
    }
    if (is("__builtin_isunordered") && call_node.arguments_count() == 2) {
        Scalar first = Scalar::F64, second = Scalar::F64, to = Scalar::I32;
        if (scalar_of(node(items[0]).type, first) &&
            scalar_of(node(items[1]).type, second) &&
            ::codegen::gen::scalar_is_float(first) &&
            ::codegen::gen::scalar_is_float(second) && scalar_of(n.type, to)) {
            Value x = value(items[0]);
            if (!x)
                return {};
            Value y = value(items[1]);
            if (!y)
                return {};
            Value first_operand_13984 = b->compare(Compare::Ne, x, x, false);
            Value second_operand_13984 = b->compare(Compare::Ne, y, y, false);
            Value test =
                op(Binary::Or, first_operand_13984, second_operand_13984);
            return b->convert(test, Scalar::I32, to);
        }
    }
    /* [ext:clang_builtin_functions] the value or pointer moved to a
       multiple of a power of two */
    bool up = is("__builtin_align_up");
    if ((up || is("__builtin_align_down") || is("__builtin_is_aligned")) &&
        call_node.arguments_count() == 2) {
        Scalar from = Scalar::I64, by = Scalar::I64;
        if (scalar_of(node(items[0]).type, from) &&
            scalar_of(node(items[1]).type, by) && from != Scalar::Bool) {
            Value v = value(items[0]);
            if (!v)
                return {};
            Value boundary = value(items[1]);
            if (!boundary)
                return {};
            Value wide = v;
            if (from != Scalar::Ptr)
                wide = b->convert(v, from, Scalar::I64);
            else
                wide = b->difference(v, b->integer(vir::Type::Ptr, 0));
            Value one = b->integer(vir::Type::I64, 1);
            Value mask = b->binary(::codegen::gen::Binary::Sub,
                                   b->convert(boundary, by, Scalar::I64), one,
                                   false, false);
            Value low = b->binary(::codegen::gen::Binary::And, wide, mask,
                                  false, false);
            if (is("__builtin_is_aligned"))
                return b->compare(Compare::Eq, low,
                                  b->integer(vir::Type::I64, 0), false);
            /* the distance to move: -low down, -value & mask up */
            Value zero = b->integer(vir::Type::I64, 0);
            Value move =
                b->binary(::codegen::gen::Binary::Sub, zero, low, false, false);
            if (up)
                move = b->binary(::codegen::gen::Binary::And,
                                 b->binary(::codegen::gen::Binary::Sub, zero,
                                           wide, false, false),
                                 mask, false, false);
            if (from == Scalar::Ptr)
                return b->offset(v, move);
            return b->convert(b->binary(::codegen::gen::Binary::Add, wide, move,
                                        false, false),
                              Scalar::I64, from);
        }
    }
    /* [ext:clang_builtin_functions] the probability is evaluated, then the
       value is the first argument's */
    if (is("__builtin_expect_with_probability") &&
        call_node.arguments_count() == 3) {
        Value v = value(items[0]);
        if (v && (!discard(items[1]) || !discard(items[2])))
            return {};
        return v;
    }
    /* ffs: one more than the index of the lowest set bit, 0 for 0 */
    if ((is("__builtin_ffs") || is("__builtin_ffsl") ||
         is("__builtin_ffsll")) &&
        call_node.arguments_count() == 1) {
        Scalar from = Scalar::I64, to = Scalar::I64;
        if (scalar_of(node(items[0]).type, from) && scalar_of(n.type, to) &&
            !::codegen::gen::scalar_is_float(from) && from != Scalar::Ptr) {
            Value v = value(items[0]);
            if (!v)
                return {};
            /* (counted on the sign-extended i64: the same trailing zeros, and
               count_zeros is defined for zero on every target, where x86-64's
               bsf is not) */
            Value count = b->convert(
                count_zeros(vir::Op::Ctz, b->convert(v, from, Scalar::I64)),
                Scalar::I64, to);
            Value plus_one = b->binary(
                Binary::Add, count,
                b->integer(::codegen::gen::scalar_type(to), 1), false, false);
            Value nonzero = b->convert(
                b->compare(Compare::Ne, v,
                           b->integer(::codegen::gen::scalar_type(from), 0),
                           false),
                Scalar::Bool, to);
            return b->binary(Binary::Mul, plus_one, nonzero, false, false);
        }
    }
    if (is("__builtin_expect") || is("__builtin_launder")) {
        Value v = value(items[0]);
        /* (the expected value is evaluated) */
        if (v && call_node.arguments_count() == 2 && !discard(items[1]))
            return {};
        return v;
    }
    handled = false;
    return {};
}

/* [stmt.return]/2,3 in an inlined body: the value, the destruction of the
   body's locals, and on to the end of the call */
bool Emitter::inline_return(const SemanticNode &n)
{
    auto return_statement_node = n.as<SemanticNode::Kind::ReturnStatement>();
    /* (a musttail return in the body in place is a return: LLVM inlines the
       function, which leaves no frame to tail call from) */
    Inlined x = inlined.back();
    if (!x.has_result) {
        if (return_statement_node.operand() &&
            !discard(return_statement_node.operand()))
            return false;
        if (!leave(x.cleanups, false))
            return false;
    } else {
        if (!return_statement_node.operand())
            return refuse("a return without a value");
        QualifiedType to;
        Value v;
        QualifiedType returned =
            record(a.entity_table[x.function].type).operand;
        if (x.in_object && x.named &&
            a.index_of(a.returned_variable(return_statement_node.operand())) ==
                x.named) {
            if (named_flag)
                b->store(
                    {.address = named_flag, .scalar = Scalar::U8, .align = 1},
                    b->integer(vir::Type::I32, 0));
            if (!leave(x.cleanups, false))
                return false;
            clear_pad_flag(named_flag);
        } else if (x.in_object) {
            if (!initialize({.at = x.result.address, .align = x.result.align},
                            returned, return_statement_node.operand()) ||
                !leave(x.cleanups, false))
                return false;
        }
        if (x.in_object) {
            b->branch(x.exit);
            return true;
        }
        if (referee_of(record(a.entity_table[x.function].type).operand, to))
            v = reference(return_statement_node.operand());
        else
            v = value(return_statement_node.operand());
        if (!v || !leave(x.cleanups, false))
            return false;
        b->store(x.result, v);
    }
    b->branch(x.exit);
    return true;
}

/* [ext:gnu_attributes] always_inline: the body of an always_inline function in place of
   its call, at every level: a call would emit a definition clang does not
   and change what the body's stack and frame builtins mean */
bool Emitter::inline_call(const SemanticNode &n, sema::Function e,
                          Optional<const Address &> into, Value &out)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    const Entity &f = a.entity_table[e];
    bool recursive = e == r.function;
    for (const Inlined &x : inlined)
        recursive = recursive || x.function == e;
    if (recursive) {
        /* (a gnu_inline body that names itself calls the external one; any
           other that is inside its own copy is called, as clang's inliner
           leaves the cycle) */
        return false;
    }
    auto refused_here = [this](const char *reason) {
        refuse(reason);
        return true;
    };
    /* [ext:gnu_labels_as_values] a label's address names one block: such a
       function is called, as clang -O0 calls it */
    if (a.takes_label_address(a.function_of(e)))
        return false;
    const SemanticNode &body = node(f.definition);
    if (body.kind != SemanticNode::Kind::FunctionBody ||
        body.as<SemanticNode::Kind::FunctionBody>().member_initializers() ||
        body.as<SemanticNode::Kind::FunctionBody>().destructions() ||
        body.as<SemanticNode::Kind::FunctionBody>().handlers())
        return refused_here("an always_inline function of this form");
    const Type &type = record(f.type);
    uint32_t declared = type.parameter_count;
    bool with_this =
        body.as<SemanticNode::Kind::FunctionBody>().parameters_count() ==
        declared + 1;
    if (type.variadic ||
        (!with_this &&
         body.as<SemanticNode::Kind::FunctionBody>().parameters_count() !=
             declared) ||
        call_node.arguments_count() != declared ||
        with_this == !call_node.object())
        return refused_here("an always_inline function of this form");
    /* (a musttail call of a function inlined here is the body in place: LLVM
       inlines it, which leaves nothing to tail call) */
    if (tail_node == n)
        tails++;
    Signature signature;
    Argument result;
    bool returns = false;
    OwnedArray<Argument> parameters;
    if (!signature_of(f.type, with_this, signature, result, returns, parameters,
                      false))
        return refused_here(signature_reason);
    bool class_result = returns && result.aggregate;
    bool inner = false;
    CheckedSpan<const QualifiedType> types =
        a.type_table.parameters(f.type.unqualified());
    /* the arguments and the object, in the order of a call of the function
       ([expr.call]/7,8; [expr.ass]/1) */
    bool outer_extend = extend_arrays;
    extend_arrays = false;
    Value object;
    if (call_node.object() && !call_node.right_first())
        object = value(call_node.object());
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    OwnedArray<Value> values;
    OwnedArray<Value> right;
    bool reversed =
        call_node.right_first() && !call_node.object() && declared == 2;
    struct ByCallee {
        QualifiedType type;
        Value at;
        /* its exception cleanup, until the body owns the object */
        size_t cleanup;
    };
    OwnedArray<ByCallee> by_callee;
    /* a class parameter is initialized where it will live */
    auto pass = [&](uint32_t i, OwnedArray<Value> &passed) {
        if (!parameters[i].aggregate)
            return argument(parameters[i], items[i], passed);
        if (!can_destroy_temporary(types[i]))
            return refuse("an argument temporary with a destructor");
        uint32_t align = align_of(types[i]);
        Value at = b->slot(a.size_of_type(types[i]), align);
        passed.append(at);
        if (!initialize({.at = at, .align = align}, types[i], items[i]))
            return false;
        /* [expr.call]/7: the caller destroys it, at the end of the full
           expression; one the callee destroys (trivial_abi), when the body
           is left */
        if (a.destroyed_by_callee(types[i])) {
            /* (destroyed if a later argument throws) */
            Cleanup c;
            size_t index = SIZE_MAX;
            if (cleanup_of(types[i], at, c)) {
                c.eh_only = true;
                index = cleanups.size();
                cleanups.append(c);
            }
            by_callee.append({.type = types[i], .at = at, .cleanup = index});
        } else
            temporary_made(types[i], at);
        return true;
    };
    if (reversed && !pass(1, right))
        return true;
    for (uint32_t i = 0; i < declared; i++)
        if (!(reversed && i == 1) && !pass(i, values))
            return true;
    for (Value v : right)
        values.append(v);
    if (call_node.object() && call_node.right_first())
        object = value(call_node.object());
    if (*why)
        return true;
    Inlined frame;
    frame.function = e;
    frame.exit = b->label();
    frame.has_result = returns;
    frame.cleanups = cleanups.size();
    frame.tries = tries.size();
    for (const ByCallee &parameter : by_callee) {
        if (parameter.cleanup != SIZE_MAX)
            cleanups[parameter.cleanup].handed_on = true;
        temporary_made(parameter.type, parameter.at);
    }
    if (class_result) {
        Address x;
        if (into)
            x = *into;
        else
            x = temporary_object(type.operand);
        frame.result = {
            .address = x.at, .scalar = Scalar::I8, .align = x.align};
        frame.in_object = true;
        frame.named = a.index_of(a.named_return_variable(
            body.as<SemanticNode::Kind::FunctionBody>().block()));
        /* (one in an inner block with a destructor is destroyed when its
           block is left without a return: not built yet) */
        QualifiedType destructible;
        inner = frame.named &&
                !declares(body.as<SemanticNode::Kind::FunctionBody>().block(),
                          frame.named) &&
                a.emitted_destructor(type.operand, destructible);
    } else if (returns) {
        uint32_t size = ::codegen::gen::scalar_size(result.scalar);
        frame.result = {.address = b->slot(size, size),
                        .scalar = result.scalar,
                        .align = size};
    }
    size_t local_mark = locals.size();
    CheckedSpan<const uint32_t> entities = a.semantics.items(
        body.as<SemanticNode::Kind::FunctionBody>().parameters_first());
    for (uint32_t i = 0;
         i < body.as<SemanticNode::Kind::FunctionBody>().parameters_count();
         i++) {
        Optional<sema::Declared> p = a.declared_in_field(entities[i]);
        Local l;
        uint32_t k = i;
        if (with_this)
            k = i - 1;
        if ((i || !with_this) && parameters[k].aggregate) {
            l.entity = p;
            l.object = true;
            l.referee = types[k];
            l.place = {.address = values[k],
                       .scalar = Scalar::I8,
                       .align = align_of(types[k])};
            locals.append(l);
            continue;
        }
        QualifiedType held;
        if (p)
            held = a.entity_table[*p].type;
        /* (an unnamed parameter has no entity: its type is the
           function's) */
        else if (!with_this)
            held = parameters[i].type;
        else if (i)
            held = parameters[i - 1].type;
        if (!add_local(p, held, l))
            return true;
        Value v = object;
        if (!with_this)
            v = b->from_piece(values[i], parameters[i].scalar);
        else if (i)
            v = b->from_piece(values[i - 1], parameters[i - 1].scalar);
        b->store(l.place, v);
    }
    bool outer_full = full_expression, outer_members = initializing_members;
    uint32_t outer_branches = branches;
    full_expression = false;
    initializing_members = false;
    branches = 0;
    inlined.append(frame);
    /* (the body's named return object is its own to its gotos) */
    bool outer_destroyed = named_destroyed;
    bool outer_inner = named_inner;
    Value outer_flag = named_flag;
    named_inner = inner;
    named_flag = {};
    Address outer_object = named_object;
    Optional<sema::Function> outer_destructor = named_destructor;
    named_destroyed = false;
    size_t outer_labels = label_scope, outer_gotos = goto_scope;
    label_scope = named_labels.size();
    goto_scope = forward_gotos.size();
    uint32_t call_location = location;
    bool outer_nodebug = nodebug_inline;
    nodebug_inline =
        nodebug_inline || a.entity_table[e].gnu_flags.has(GnuFlag::Nodebug);
    bool ok = statement(body.as<SemanticNode::Kind::FunctionBody>().block());
    if (ok && !b->is_terminated()) {
        /* [stmt.return]/2: flowing off the end of a value-returning
           function is undefined */
        if (returns)
            b->trap();
        else if (leave(frame.cleanups, false))
            b->branch(frame.exit);
    }
    inlined.resize(inlined.size() - 1);
    named_destroyed = outer_destroyed;
    named_inner = outer_inner;
    named_flag = outer_flag;
    named_object = outer_object;
    named_destructor = outer_destructor;
    named_labels.resize(label_scope);
    forward_gotos.resize(goto_scope);
    label_scope = outer_labels;
    goto_scope = outer_gotos;
    full_expression = outer_full;
    initializing_members = outer_members;
    branches = outer_branches;
    extend_arrays = outer_extend;
    locals.resize(local_mark);
    if (!ok || *why)
        return true;
    b->place(frame.exit);
    /* (the rest of the calling statement is at its line again) */
    nodebug_inline = outer_nodebug;
    location = call_location;
    if (location)
        b->location(location);
    cleanups.resize(frame.cleanups);
    if (class_result)
        out = frame.result.address;
    else if (returns)
        out = b->load(frame.result);
    return true;
}

} // namespace cplusplus::codegen::virbuild
