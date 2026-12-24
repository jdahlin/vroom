/* call: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"
#include "frontend/microsoft-long-double.h"

namespace cplusplus::codegen::virbuild
{

/* [ext:gnu_attributes] the always_inline function a callee names through its address, `(&f)(x)`
   or a template argument's ([temp.param]/6), whose body stands in place of this call too; any
   other callee as it is: its address is called, and a builtin is known by its spelling */
SemanticIndex Emitter::always_inline_named(SemanticIndex callee)
{
    SemanticIndex named = callee;
    for (;;) {
        const SemanticNode &x = node(named);
        if (x.kind == SemanticNode::Kind::Address)
            named = x.as<SemanticNode::Kind::Address>().operand();
        else if (x.kind == SemanticNode::Kind::Indirection)
            named = x.as<SemanticNode::Kind::Indirection>().operand();
        else if (x.kind == SemanticNode::Kind::Conversion &&
                 static_cast<ConversionKind>(x.op) ==
                     ConversionKind::FunctionToPointer)
            named = x.as<SemanticNode::Kind::Conversion>().operand();
        else
            break;
    }
    if (node(named).kind != SemanticNode::Kind::Entity)
        return callee;
    const Entity &f = a.entity_table[node(named).declared_a()];
    if (f.kind != Entity::Kind::Function ||
        !f.gnu_flags.has(GnuFlag::AlwaysInline) ||
        f.gnu_flags.has(GnuFlag::CompilerBuiltin))
        return callee;
    /* (one of more target features than this function has is called, as clang) */
    if (named != callee &&
        !r.unit.may_inline(r.unit.symbol_of(node(named).declared_a()),
                           {.index = r.symbol}))
        return callee;
    return named;
}

Value Emitter::call(const SemanticNode &n, Optional<const Address &> into)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    /* [class.copy.assign]/9: a trivial assignment operator copies the
       object's bytes, no function is called; written as an operator, the
       right operand first ([expr.ass]/1) */
    if (call_node.object() && !call_node.virtual_call() &&
        call_node.arguments_count() == 1 &&
        node(call_node.callee()).kind == SemanticNode::Kind::Entity &&
        a.entity_table[node(call_node.callee()).declared_a()].trivial) {
        SemanticIndex item = a.semantics.nodes(call_node.arguments_first())[0];
        Value from;
        if (call_node.right_first())
            from = reference(item);
        Value to = value(call_node.object());
        if (to && !call_node.right_first())
            from = reference(item);
        if (!to || !from)
            return {};
        uint32_t align = align_of(n.type);
        copy_object({.at = to, .align = align}, {.at = from, .align = align},
                    n.type);
        return to;
    }
    if (node(call_node.callee()).kind ==
        SemanticNode::Kind::MemberPointerAccess)
        return member_function_call(n, into);
    if (call_node.virtual_call())
        return virtual_call(n, into);
    /* the function named, or its address ([conv.func]) */
    SemanticIndex named = call_node.callee();
    /* [expr.ref]/1: a static member named through an object, which is
       evaluated before the arguments ([expr.call]/8) */
    if (node(named).kind == SemanticNode::Kind::Comma) {
        if (!discard(node(named).as<SemanticNode::Kind::Comma>().left()))
            return {};
        named = node(named).as<SemanticNode::Kind::Comma>().right();
    }
    SemanticIndex function = named;
    if (node(named).kind == SemanticNode::Kind::Conversion &&
        static_cast<ConversionKind>(node(named).op) ==
            ConversionKind::FunctionToPointer)
        named = node(named).as<SemanticNode::Kind::Conversion>().operand();
    else
        named = always_inline_named(named);
    if (node(named).kind != SemanticNode::Kind::Entity ||
        a.entity_table[node(named).declared_a()].kind !=
            Entity::Kind::Function) {
        if (call_node.object())
            return refused("a member call through a pointer");
        /* [expr.call]/1: a prvalue of function pointer type, evaluated
           before the arguments ([expr.call]/8) */
        QualifiedType pointer = node(function).type;
        /* [expr.call]/1: a function lvalue, its address */
        if (record(pointer).kind == Type::Kind::Function) {
            Address target;
            if (!address_of(function, target))
                return {};
            NodeList passed = a.semantics.nodes(call_node.arguments_first());
            pending_tail = tail_node == n;
            return call_symbol(target.at, pointer, record(pointer).non_throwing,
                               {}, passed, into);
        }
        if (record(pointer).kind != Type::Kind::Pointer)
            return refused("a call of what is not a function pointer");
        QualifiedType function_type = record(pointer).operand;
        if (record(function_type).kind != Type::Kind::Function)
            return refused("a call of what is not a function pointer");
        Value callee = value(function);
        if (!callee)
            return {};
        NodeList items = a.semantics.nodes(call_node.arguments_first());
        pending_tail = tail_node == n;
        return call_symbol(callee, function_type,
                           record(function_type).non_throwing, {}, items, into);
    }
    sema::Declared e = node(named).declared_a();
    const Entity &f = a.entity_table[e];
    if (f.kind != Entity::Kind::Function || f.immediate) {
        /* [expr.const]/13: an immediate invocation is its value */
        Scalar s = Scalar::I64;
        if (f.immediate && n.evaluation == Constness::Constant &&
            scalar_of(n.type, s) && s != Scalar::Ptr)
            return constant(s, n.value);
        /* (of a void function: nothing, and no refusal) */
        if (f.immediate && record(n.type).kind == Type::Kind::Fundamental &&
            record(n.type).fundamental == FundamentalType::Void)
            return {};
        return refused("a call of an immediate function");
    }
    if (f.gnu_flags & GnuFlag::CoroutineBuiltin) {
        OwnedBuffer spelled;
        a.token_spelling(node(named).at, spelled.get());
        Name whole = {.text = spelled.data(), .length = spelled.size()};
        if (whole.starts_with("__builtin_"))
            return coroutine_builtin(n, whole.from(10));
    }
    /* [ext:gnu_library_builtins] std::move, forward, addressof and their
       kin: the argument's object, no call */
    if (a.cxx_library_builtin(a.function_or_variable_of(e))) {
        if (call_node.arguments_count() != 1)
            return refused("a library builtin of several arguments");
        return reference(a.semantics.nodes(call_node.arguments_first())[0]);
    }
    if (r.windows) {
        /* UCRT's _setjmp takes the frame as a second argument (what its
           unwinding longjmp walks to) */
        OwnedBuffer called_name;
        a.token_spelling(node(named).at, called_name.get());
        Name called = {.text = called_name.data(),
                       .length = called_name.size()};
        if (called == "_setjmp" || called == "setjmp") {
            SymbolIndex setjmp_symbol = r.unit.symbol_of(e);
            if (call_node.arguments_count() != 1 || !setjmp_symbol)
                return refused("a setjmp of another form");
            NodeList passed = a.semantics.nodes(call_node.arguments_first());
            Value buffer = value(passed[0]);
            if (!buffer)
                return {};
            Signature two;
            two.microsoft();
            two.result(Scalar::I32);
            two.parameter(Scalar::Ptr);
            two.parameter(Scalar::Ptr);
            const std::array<Value, 2> arguments = {buffer,
                                                    b->frame_address(0)};
            return b->call(b->symbol_address(setjmp_symbol.index), two,
                           arguments.data(), 2, Scalar::I32, true);
        }
    }
    /* [meta.const.eval]/1: evaluated at run time, false */
    Scalar answered = Scalar::I64;
    if ((f.gnu_flags & GnuFlag::IsConstantEvaluated) &&
        scalar_of(n.type, answered))
        return constant(answered, 0);
    if (f.gnu_flags & GnuFlag::CompilerBuiltin) {
        bool handled = false;
        Value v = builtin(n, node(named).at, into, handled);
        if (handled)
            return v;
    }
    /* (a long double __builtin_ of a library function, which clang folds
       with constant arguments: the library may not be linked) */
    if (wide(n.type)) {
        OwnedBuffer spelled;
        a.token_spelling(node(named).at, spelled.get());
        Name whole = {.text = spelled.data(), .length = spelled.size()};
        Wide w = wide_kind(n.type);
        bool signaling = whole == "__builtin_nansl";
        if ((signaling || whole == "__builtin_nanl") &&
            call_node.arguments_count() == 1 &&
            (w == Wide::Quad || w == Wide::X87)) {
            int fraction = 112;
            if (w == Wide::X87)
                fraction = VSOFTFLOAT_X87_80;
            common::F128U q = 0;
            if (nan_literal(a.semantics.nodes(call_node.arguments_first())[0],
                            fraction, signaling, q)) {
                Address out;
                if (into)
                    out = *into;
                else
                    out = temporary_object(n.type);
                store_quad(out, w, q);
                return out.at;
            }
        }
        if ((whole == "__builtin_huge_vall" || whole == "__builtin_infl") &&
            !call_node.arguments_count() &&
            (w == Wide::Quad || w == Wide::X87)) {
            Address out;
            if (into)
                out = *into;
            else
                out = temporary_object(n.type);
            store_quad(out, w, static_cast<common::F128U>(0x7fff) << 112);
            return out.at;
        }
        /* the sign bit cleared: no library call */
        if (whole == "__builtin_fabsl" && call_node.arguments_count() == 1 &&
            (w == Wide::Quad || w == Wide::X87)) {
            Address from;
            if (!wide_operand(a.semantics.nodes(call_node.arguments_first())[0],
                              from))
                return {};
            Address out;
            if (into)
                out = *into;
            else
                out = temporary_object(n.type);
            uint64_t sign = uint64_t{1} << 63;
            if (w == Wide::X87)
                sign = 0x8000;
            Value low = word_at(from, 0), high = word_at(from, 1);
            store_words(out, low, op(Binary::And, high, word(~sign)));
            return out.at;
        }
        SemanticIndex literal = {};
        if (whole == "__builtin_ceill" && call_node.arguments_count() == 1)
            literal = a.semantics.nodes(call_node.arguments_first())[0];
        if (literal && node(literal).kind == SemanticNode::Kind::Constant &&
            (w == Wide::Quad || w == Wide::X87)) {
            OwnedBuffer digits;
            a.token_spelling(node(literal).at, digits.get());
            size_t length = digits.size();
            if (length && (digits.data()[length - 1] == 'l' ||
                           digits.data()[length - 1] == 'L')) {
                int precision = 112;
                if (w == Wide::X87)
                    precision = VSOFTFLOAT_X87_80;
                common::F128U q =
                    ceiling(common::softfloat_parse_with_precision(
                        digits.data(), length - 1, precision));
                Address out;
                if (into)
                    out = *into;
                else
                    out = temporary_object(n.type);
                store_quad(out, w, q);
                return out.at;
            }
        }
        if (whole.starts_with("__builtin_") && !*library_builtin(whole) &&
            whole != "__builtin_powil")
            return refused("a call of a builtin or attributed function");
    }
    /* [ext:gnu_library_builtins] memcpy of a constant size is the copy: no
       call, so no address of a local leaves */
    bool library =
        f.gnu_flags.has(GnuFlag::LibraryFunction) ||
        (r.builtin_functions && f.c_language_linkage && !f.definition);
    if (library && call_node.arguments_count() == 3 && !into) {
        OwnedBuffer spelled;
        a.token_spelling(node(named).at, spelled.get());
        Name whole = {.text = spelled.data(), .length = spelled.size()};
        NodeList items = a.semantics.nodes(call_node.arguments_first());
        const SemanticNode &size = node(items[2]);
        /* (-fno-builtin-memcpy: the plain name is an ordinary call) */
        if (((whole == "memcpy" && r.builtin_memcpy) ||
             whole == "__builtin_memcpy") &&
            size.evaluation == Constness::Constant && size.value &&
            size.value <= inline_copy_limit()) {
            Value to = value(items[0]);
            if (!to)
                return {};
            Value from = value(items[1]);
            if (!from)
                return {};
            if (size.value < 64 ||
                !lane_operations().copy({.address = to}, {.address = from},
                                        size.value))
                b->copy(to, 1, from, 1, size.value);
            return to;
        }
    }
    bool always = f.gnu_flags.has(GnuFlag::AlwaysInline) &&
                  !f.gnu_flags.has(GnuFlag::CompilerBuiltin);
    /* (one with a dynamic exception specification is called: its filter is
       a frame's own) */
    bool filtering = always && r.exceptions && has_filter(f);
    /* what changes nothing about how a call is made */
    GnuFlags harmless = {
        GnuFlag::Noinline, GnuFlag::Noreturn, GnuFlag::Nothrow,
        GnuFlag::LibraryFunction, GnuFlag::Overloadable, GnuFlag::EnableIf,
        GnuFlag::DefaultVisibility, GnuFlag::HiddenVisibility, GnuFlag::Used,
        GnuFlag::Weak, GnuFlag::WeakImport, GnuFlag::Section, GnuFlag::Aligned,
        GnuFlag::AbiTag, GnuFlag::ExcludeFromExplicitInstantiation,
        GnuFlag::Nonnull, GnuFlag::NonnullAll, GnuFlag::DiagnoseIf,
        GnuFlag::Nodebug, GnuFlag::NoInstrument, GnuFlag::NoStackProtector,
        /* (pass_object_size: the size is no argument of the call here) */
        GnuFlag::PassObjectSize,
        /* (the callee keeps more registers than the
                            caller counts on) */
        GnuFlag::PreserveMost, GnuFlag::PreserveAll,
        /* (ignored: no target here is Windows) */
        GnuFlag::Dllimport,
        /* (not inlined: the external definition's) */
        GnuFlag::InlineDefinition,
        /* (the symbol's linkage: the entity's own) */
        GnuFlag::InternalLinkage};
    /* (always_inline: inlined here, or defined elsewhere and called) */
    GnuFlags inlinable = {GnuFlag::AlwaysInline};
    auto changing = f.gnu_flags.raw() & ~harmless.raw();
    if (always)
        changing &= ~inlinable.raw();
    /* a builtin that is a call of the C library's function of that name */
    uint32_t library_symbol = 0;
    if (changing == GnuFlags{GnuFlag::CompilerBuiltin}.raw()) {
        OwnedBuffer spelled;
        a.token_spelling(node(named).at, spelled.get());
        Name whole = {.text = spelled.data(), .length = spelled.size()};
        const char *library_name = library_builtin(whole);
        if (r.windows)
            library_name = frontend::microsoft_library_function(library_name);
        if (*library_name)
            library_symbol = r.unit.cpu_symbol(library_name, 0).index;
        if (library_symbol)
            changing = 0;
    }
    if (changing) {
        Stencil stencil;
        if (r.target == vir::Target::X8664linux &&
            f.gnu_flags.has(GnuFlag::CompilerBuiltin)) {
            OwnedBuffer spelled;
            a.token_spelling(node(named).at, spelled.get());
            Name whole = {.text = spelled.data(), .length = spelled.size()};
            Value made;
            if (x86_instruction(n, whole, made) ||
                x86_string_compare(n, whole, into, made) ||
                x86_lanes(n, whole, into, made))
                return made;
            if (whole == "__builtin_ia32_pblendvb128" &&
                call_node.arguments_count() == 3) {
                if (blend_bytes(n, into, made))
                    return made;
                return {};
            }
            if (*why)
                return {};
            if (r.unit.stencil(n, a.function_of(e), &stencil)) {
                if (stencil.op.kind != ::codegen::X86Operator::Kind::None)
                    return operator_call(n, stencil.op, into);
                return stencil_call(n, stencil, into);
            }
        }
        return refused("a call of a builtin or attributed function");
    }
    if (always && !filtering && f.definition) {
        Value inlined_value;
        if (inline_call(n, a.function_of(e), into, inlined_value))
            return inlined_value;
    }
    if (r.target == vir::Target::X8664linux &&
        instruction_call(a.function_of(e), call_node.arguments_count())) {
        OwnedBuffer spelled;
        a.token_spelling(node(named).at, spelled.get());
        Value made;
        if (x86_instruction(
                n, {.text = spelled.data(), .length = spelled.size()}, made))
            return made;
        return refused("a call of an instruction's header function");
    }
    SymbolIndex symbol = {.index = library_symbol};
    /* __builtin_powil is a call of a run-time helper, not of powil: x87's
       where long double is, binary128's, or double's where it is no wider */
    if (!symbol) {
        OwnedBuffer spelled;
        a.token_spelling(node(named).at, spelled.get());
        Name whole = {.text = spelled.data(), .length = spelled.size()};
        if (whole == "__builtin_powil") {
            const char *helper = "__powitf2";
            if (r.target == vir::Target::X8664linux)
                helper = "__powixf2";
            else if (a.size_of_type(n.type) == 8)
                helper = "__powidf2";
            symbol = r.unit.cpu_symbol(helper, 0);
        }
    }
    if (!symbol)
        symbol = r.unit.symbol_of(e);
    if (!symbol)
        return refused("a callee without a symbol");
    /* [expr.call]/7: the object argument and the arguments are
       indeterminately sequenced; clang evaluates the object first */
    Value object;
    if (call_node.object() && call_node.right_first())
        late_object = call_node.object();
    else if (call_node.object()) {
        object = value(call_node.object());
        if (!object)
            return {};
    }
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    pending_tail = tail_node == n;
    /* a non-member (or explicit object) assignment operator written as an
       operator */
    right_first = call_node.right_first() && !call_node.object();
    psabi_calls(symbol, node(named).at, f.type, items);
    Value called = call_symbol(b->symbol_address(symbol.index), f.type,
                               function_cannot_throw(f), object, items, into);
    /* [dcl.attr.noreturn]/2: what follows is not reached ([impl.clang] at -O0 the rest of the
       expression is still lowered: what it names has a symbol) */
    if (f.gnu_flags.has(GnuFlag::Noreturn) && !*why && !r.keep_variables)
        b->trap();
    return called;
}

} // namespace cplusplus::codegen::virbuild
