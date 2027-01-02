/*
 * scopes.cpp: what C does where a scope is left (doc/PLAN-c-lowering.md): a `cleanup` variable's function is called, and
 * the stack is given back to where it was before a variable length array.
 *
 * The open scopes are a tree, `scopes`: each such variable is a node, whose parent is the one open at its declaration.  A
 * jump leaves the nodes from the innermost one to the one that its label is in.  A label that is not placed yet has no
 * known scope: the jump goes to a block of its own, made after the body, that leaves them and goes on to the label.  So
 * do the landing pads, which an exception's unwinding enters.
 */
#include <array>
#include <optional>
#include <stdint.h>

#include "lowering.h"

namespace cc::lower
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::Scalar;
using Kind = AstNodeKind;

/* ---------------- variable length arrays ---------------- */

bool Lowering::is_variable_array(AstQualifiedType t) const
{
    const Ctype &type = type_of(t);
    return type.kind == AstTypeKind::Array && (type.flags & AstTypeFlagVla);
}

/* C11 6.7.6.2p5: each size expression of t is evaluated here, and its value is the size's from here on */
void Lowering::capture_lengths(AstQualifiedType t)
{
    for (;;) {
        const Ctype &type = type_of(t);
        if (type.kind != AstTypeKind::Pointer &&
            type.kind != AstTypeKind::Array)
            return;
        if (is_variable_array(t) && type.n) {
            const Tree size(unit, static_cast<uint32_t>(type.n));
            bool is_captured = size.kind() == Kind::Number;
            for (const Length &known : lengths)
                is_captured |= known.size == size.number();
            if (!is_captured) {
                const Value n = length(size);
                if (is_declined())
                    return;
                /* (sizeof reads it in any block after) */
                const Value kept = b->slot(8, 8);
                b->store({.address = kept, .scalar = Scalar::I64, .align = 8},
                         n);
                lengths.push_back({.size = size.number(), .slot = kept});
            }
        }
        t = type.base;
    }
}

Value Lowering::length(Tree size)
{
    for (const Length &known : lengths)
        if (known.size == size.number())
            return b->load(
                {.address = known.slot, .scalar = Scalar::I64, .align = 8});
    const auto n = number_of(size.type());
    if (!n)
        decline("an array size of this type");
    const Value v = value(size);
    if (is_declined())
        return {};
    return converted(v, *n, {.scalar = Scalar::I64});
}

/* the bytes of an object of type t */
Value Lowering::extent(AstQualifiedType t)
{
    const Ctype &type = type_of(t);
    if (!is_variable_array(t))
        return b->integer(vir::Type::I64, static_cast<int64_t>(type.size));
    const Value n = length(Tree(unit, static_cast<uint32_t>(type.n)));
    if (is_declined())
        return {};
    const Value each = extent(type.base);
    if (is_declined())
        return {};
    return b->binary(Binary::Mul, n, each, false, false);
}

Value Lowering::size_of(SizeofTree e)
{
    if (e.captures())
        capture_lengths(e.of());
    else if (e.operand() && e.operand().kind() != Kind::Variable)
        discard(e.operand());
    if (is_declined())
        return {};
    return b->convert(extent(e.of()), Scalar::U64, scalar(e.type()));
}

void Lowering::variable_array(SymbolId s, bool is_zero)
{
    const Value bytes = extent(symbol(s).ty);
    if (is_declined())
        return;
    const Place saved = {
        .address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    b->store(saved, b->stack_save());
    open_scope({.stack = saved.address});
    /* (the stack is aligned to 16: for more, room to round the address up) */
    const uint32_t align = object_alignment(s);
    Value room = bytes;
    if (align > 16)
        room = b->binary(Binary::Add, bytes,
                         b->integer(vir::Type::I64, align - 16), false, false);
    Value at = b->stack_allocate(room);
    if (align > 16)
        at = b->align_up(at, align);
    b->store({.address = local(s), .scalar = Scalar::Ptr, .align = 8}, at);
    if (!is_zero && !unit->o->autozero)
        return;
    /* = {}: in words, of which the last may be the padding's */
    const Value count =
        b->binary(Binary::And,
                  b->binary(Binary::Add, bytes, b->integer(vir::Type::I64, 7),
                            false, false),
                  b->integer(vir::Type::I64, -8), false, false);
    const Place done = {
        .address = b->slot(8, 8), .scalar = Scalar::I64, .align = 8};
    const Value zero = b->integer(vir::Type::I64, 0);
    const Label test = b->label(), body = b->label(), end = b->label();
    b->store(done, zero);
    b->branch(test);
    b->place(test);
    b->branch_if(b->compare(Compare::Lt, b->load(done), count, false), body,
                 end);
    b->place(body);
    const Value offset = b->load(done);
    b->store(
        {.address = b->offset(at, offset), .scalar = Scalar::I64, .align = 8},
        zero);
    b->store(done, b->binary(Binary::Add, offset, b->integer(vir::Type::I64, 8),
                             false, false));
    b->branch(test);
    b->place(end);
}

/* alloca's memory outlives the arrays around it: what they give back ends above it */
void Lowering::keep_allocation()
{
    Value now;
    for (uint32_t n = innermost; n; n = scopes[n - 1].parent)
        if (const Value saved = scopes[n - 1].stack; saved.id) {
            if (!now.id)
                now = b->stack_save();
            b->store({.address = saved, .scalar = Scalar::Ptr, .align = 8},
                     now);
        }
}

/* ---------------- scopes ---------------- */

void Lowering::open_scope(Scope s)
{
    s.parent = innermost;
    scopes.push_back(s);
    innermost = scopes.size();
}

/* [ext:gnu_attributes] cleanup(f): f(&variable) */
void Lowering::clean_up(const Scope &s, Label pad)
{
    const Sym &y = symbol(s.variable);
    const SymbolId f = canonical(SymbolId{unit->attr[y.attrs].cleanup});
    Value address = local(s.variable);
    if (is_variable_array(y.ty))
        address =
            b->load({.address = address, .scalar = Scalar::Ptr, .align = 8});
    if (is_declined())
        return;
    codegen::gen::Signature signature;
    const FunctionAbi convention = func_abi(unit, symbol(f).ty);
    if (convention == FunctionAbi::Ms)
        signature.microsoft();
    if (convention == FunctionAbi::PreserveNone)
        signature.preserve_none();
    signature.parameter(Scalar::Ptr);
    if (!(symbol(f).flags & AstSymbolFlagNothrow))
        b->unwind_to(pad);
    b->call(b->symbol_address(static_cast<uint32_t>(f)), signature, &address, 1,
            Scalar::Ptr, false);
    b->unwind_to({});
}

/* leaves the scopes from `from` to `to`, which is around them or beside them; the stack stays as it is for a return,
   which gives all of it back */
void Lowering::leave_scopes(uint32_t from, uint32_t to, bool returns)
{
    Value stack;
    while (from != to && !is_declined()) {
        if (from < to) {
            to = scopes[to - 1].parent;
            continue;
        }
        const Scope s = scopes[from - 1];
        if (s.stack.id)
            stack = s.stack;
        else
            clean_up(s, landing_pad(s.parent));
        from = s.parent;
    }
    if (stack.id && !returns && !is_declined())
        b->stack_restore(
            b->load({.address = stack, .scalar = Scalar::Ptr, .align = 8}));
}

/* the end of the block that began in scope `outer` */
void Lowering::close_scopes(uint32_t outer)
{
    if (innermost != outer && !b->is_terminated())
        leave_scopes(innermost, outer, false);
    innermost = outer;
}

/* where a jump from here to the label goes */
Label Lowering::jump_target(LabelId l)
{
    const Label to = label(l);
    if (!innermost || is_declined())
        return to;
    const Label way = b->label();
    jumps.push_back(
        {.at = way, .to = l, .from = innermost, .location = location});
    return way;
}

void Lowering::jump(Label to, uint32_t scope)
{
    leave_scopes(innermost, scope, false);
    if (!is_declined())
        b->branch(to);
}

/* ---------------- exceptions ---------------- */

/* -fexceptions: the landing pad of a call in `scope`; none: nothing is cleaned up */
Label Lowering::landing_pad(uint32_t scope)
{
    if (!unit->o->eh || !unit->o->cfi || !unit->eh_resume_sym)
        return {};
    while (scope && scopes[scope - 1].stack.id)
        scope = scopes[scope - 1].parent;
    if (!scope)
        return {};
    Label &pad = scopes[scope - 1].pad;
    if (!pad.id)
        pad = b->label();
    return pad;
}

/* the blocks of the jumps and the landing pads, after the body */
void Lowering::finish_scopes()
{
    for (uint32_t i = 0; i < jumps.size() && !is_declined(); i++) {
        const Jump j = jumps[i];
        b->place(j.at);
        b->location(j.location);
        const UserLabel to = labels[static_cast<uint32_t>(j.to) - first_label];
        leave_scopes(j.from, to.scope, false);
        if (!is_declined())
            b->branch(to.at);
    }
    bool any = false;
    for (const Scope &s : scopes)
        any |= s.pad.id != 0;
    if (!any || is_declined())
        return;
    b->personality(unit->eh_personality_sym);
    const Place exception = {
        .address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    const Label resume = b->label(), terminate = b->label();
    /* (a scope's parent is before it) */
    for (uint32_t n = scopes.size(); n; n--) {
        const Scope s = scopes[n - 1];
        if (s.pad.id) {
            b->store(exception, b->landing_pad(s.pad, false));
            if (!s.run.id)
                scopes[n - 1].run = b->label();
            b->branch(scopes[n - 1].run);
        }
        if (!scopes[n - 1].run.id)
            continue;
        b->place(scopes[n - 1].run);
        clean_up(s, terminate);
        if (is_declined())
            return;
        uint32_t outer = s.parent;
        while (outer && scopes[outer - 1].stack.id)
            outer = scopes[outer - 1].parent;
        Label then = resume;
        if (outer) {
            if (!scopes[outer - 1].run.id)
                scopes[outer - 1].run = b->label();
            then = scopes[outer - 1].run;
        }
        b->branch(then);
    }
    b->place(resume);
    b->resume(b->load(exception));
    /* a cleanup that throws ends the program, as clang's */
    b->landing_pad(terminate, true);
    codegen::gen::Signature nothing;
    const Value none;
    b->call(b->symbol_address(unit->eh_terminate_sym), nothing, &none, 0,
            Scalar::Ptr, false);
    b->trap();
}

} // namespace cc::lower
