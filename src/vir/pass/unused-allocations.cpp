/*
 * unused-allocations (from -O1): memory from malloc, calloc or operator new that is only written,
 * tested for null and freed is not allocated, as clang's.
 *
 *     v1 = call @malloc (24)
 *     v2 = i2p v1
 *     store.1 v2, 1                =>     (nothing)
 *     v3 = ptradd v2, 8
 *     store.8 v3, @toggle_value
 *     call @free (v2)
 *
 * What is left of an object made, filled in and thrown away once the calls on it are inlined
 * (Shootout/objinst).  The allocation may be taken to succeed: a test for null of its result is
 * false.  Its address is followed through conversions and additions; any other reader (a load
 * whose value is used, a store of the address, a call, a block parameter) keeps the memory.
 * A loop that did no more than fill it in goes with it (delete-loops).
 */
#include <array>
#include <string.h>

#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

struct NamedFunction {
    const char *name;
    vir::LibraryFunction function;
};

/* (for virtest: the compiler's host tells which symbols are the library's) */
constexpr auto named_functions = std::to_array<NamedFunction>({
    {.name = "malloc", .function = vir::LibraryFunction::Malloc},
    {.name = "calloc", .function = vir::LibraryFunction::Calloc},
    {.name = "free", .function = vir::LibraryFunction::Free},
    {.name = "memset", .function = vir::LibraryFunction::Memset},
    {.name = "memcpy", .function = vir::LibraryFunction::Memcpy},
});

struct Allocations {
    vir::Function *f = nullptr;
    const vir::PassContext *ctx = nullptr;
    uint32_t *memory =
        nullptr; /* per value: the allocation it points into, or 0 */
    uint32_t *uses = nullptr;
    uint8_t *kept = nullptr; /* per allocation */

    vir::LibraryFunction called(const vir::Insn &in) const;
    bool uses_as_address(const vir::Insn &in, uint32_t v, uint32_t of) const;
    bool find();
    void follow();
    uint32_t remove();
};

vir::LibraryFunction Allocations::called(const vir::Insn &in) const
{
    if (in.op != vir::Op::Call || (in.flags & vir::VirInsnFlagCallMusttail))
        return vir::LibraryFunction::None;
    const vir::Insn &callee = f->insns[in.a];
    if (callee.op != vir::Op::Symaddr || callee.b || callee.c)
        return vir::LibraryFunction::None;
    if (ctx->unit) {
        const char *name = ctx->unit->symbols[callee.a].name;
        for (const NamedFunction &known : named_functions)
            if (!strcmp(name, known.name))
                return known.function;
    } else if (ctx->simplify_host) {
        return ctx->simplify_host->library_function(ctx->simplify_host->host,
                                                    &callee);
    }
    return vir::LibraryFunction::None;
}

bool is_allocation(vir::LibraryFunction function)
{
    return function == vir::LibraryFunction::Malloc ||
           function == vir::LibraryFunction::Calloc ||
           function == vir::LibraryFunction::OperatorNew;
}

/* the allocations: whether there is any */
bool Allocations::find()
{
    bool any = false;

    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        if (f->insns[v].type == vir::Type::Void ||
            !is_allocation(called(f->insns[v])))
            continue;
        memory[v] = v;
        any = true;
    }
    return any;
}

/* in, which reads an address of allocation `of`, does no more than the allocation may be left out
   with: it writes there, frees it, tests it for null or makes another address of it */
bool Allocations::uses_as_address(const vir::Insn &in, uint32_t v,
                                  uint32_t of) const
{
    switch (in.op) {
    case vir::Op::I2p:
    case vir::Op::P2i:
        return true;
    case vir::Op::Ptradd:
        return memory[in.b] != of;
    case vir::Op::Load:
        return !uses[v] && !(in.flags & vir::VirInsnFlagVol);
    case vir::Op::Store:
    case vir::Op::Memset:
    case vir::Op::Memcpy:
        return memory[in.b] != of && !(in.flags & vir::VirInsnFlagVol);
    case vir::Op::Icmp: {
        const vir::Insn &other = f->insns[in.b];
        const vir::IntCondition c = vir::int_condition(&in);
        return other.op == vir::Op::Iconst && !other.b && !other.c &&
               (c == vir::IntCondition::Eq || c == vir::IntCondition::Ne);
    }
    case vir::Op::Call: {
        const vir::LibraryFunction function = called(in);
        const uint32_t *list = &f->extra[in.c];
        if (!list[0] || memory[list[1]] != of)
            return false;
        for (uint32_t i = 2; i <= list[0]; i++)
            if (memory[list[i]] == of)
                return false;
        return function == vir::LibraryFunction::Free ||
               function == vir::LibraryFunction::OperatorDelete ||
               function == vir::LibraryFunction::Memset ||
               function == vir::LibraryFunction::Memcpy;
    }
    default:
        return false;
    }
}

/* marks what points into each allocation, and the allocations something else reads.  (A value is
   made before its readers but round a loop, through a block parameter, which keeps it.) */
void Allocations::follow()
{
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::Insn &in = f->insns[v];
        vir::OperandIterator it = {};

        vir::operand_iterator_init(&it, f, &in, false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));) {
            const uint32_t of = memory[*o];
            if (!of)
                continue;
            if (!uses_as_address(in, v, of)) {
                kept[of] = 1;
                continue;
            }
            /* (memset and memcpy return their destination) */
            if (in.op == vir::Op::I2p || in.op == vir::Op::P2i ||
                in.op == vir::Op::Ptradd ||
                (in.op == vir::Op::Call && in.type != vir::Type::Void))
                memory[v] = of;
        }
    }
}

/* takes out the allocations nothing keeps, and what reads them; how many instructions */
uint32_t Allocations::remove()
{
    uint32_t removed = 0;

    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::Insn &in = f->insns[v];
        uint32_t of = memory[v];

        if (!of && in.op != vir::Op::Nop) {
            vir::OperandIterator it = {};

            vir::operand_iterator_init(&it, f, &in, false);
            for (uint32_t *o = nullptr;
                 !of && (o = vir::operand_iterator_next(&it));)
                of = memory[*o];
        }
        if (!of || kept[of])
            continue;
        if (in.op == vir::Op::Icmp) {
            const bool not_null =
                vir::int_condition(&in) == vir::IntCondition::Ne;
            in = vir::Insn{.op = vir::Op::Iconst,
                           .type = vir::Type::I32,
                           .b = static_cast<uint32_t>(not_null)};
        } else {
            in = vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
        }
        removed++;
    }
    if (!removed)
        return 0;
    for (auto &d : common::vspan(f->debug_values, f->debug_value_count))
        if (d.value && f->insns[d.value].op == vir::Op::Nop)
            d.value = 0;
    return removed;
}

} // namespace

bool unused_allocations_run(vir::Function *f, vir::PassContext *ctx)
{
    Allocations pass = {.f = f, .ctx = ctx};
    bool any = false;

    for (uint32_t v = f->constant_count; v < f->insn_count && !any; v++)
        any = is_allocation(pass.called(f->insns[v]));
    if (!any)
        return false;
    const size_t values = f->insn_count;
    common::AutoFree lists =
        static_cast<uint32_t *>(calloc(2 * values, sizeof(uint32_t)));
    common::AutoFree kept = static_cast<uint8_t *>(calloc(values, 1));
    if (!lists || !kept)
        return false;
    pass.memory = lists;
    pass.uses = pass.memory + values;
    pass.kept = kept;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::OperandIterator it = {};

        vir::operand_iterator_init(&it, f, &f->insns[v], false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            pass.uses[*o]++;
    }
    if (!pass.find())
        return false;
    pass.follow();
    const uint32_t removed = pass.remove();
    if (!removed)
        return false;
    ctx->changes += removed;
    /* (a loop that filled it in may have nothing left to do) */
    if (vir::canon(f))
        vir::delete_loops_run(f, ctx);
    return true;
}

} // namespace vir
