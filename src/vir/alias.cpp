/* Which accesses touch which bytes: include/vir/alias.h. */
#include "vir-internal.h"
#include "port/reserve.h"
#include "pass/library-calls.h"
#include "vir/alias.h"
#include "vir/pass.h"

namespace vir::alias
{

bool slot_address(const vir::Function *f, uint32_t v, uint32_t *slot,
                  int64_t *offset)
{
    if (v >= f->insn_count || f->insns[v].op != vir::Op::Slotaddr)
        return false;
    *slot = f->insns[v].a;
    *offset = static_cast<int64_t>(static_cast<uint64_t>(f->insns[v].b) |
                                   static_cast<uint64_t>(f->insns[v].c) << 32);
    return true;
}

uint32_t access_bytes(const vir::Function *f, const vir::Insn *in)
{
    vir::Type type = in->type;

    if (in->op == vir::Op::Store && in->b < f->insn_count)
        type = f->insns[in->b].type;
    if (vir::type_is_vector(type))
        return vir::type_size(type);
    return 1u << vir::insn_width_log2(in->flags);
}

uint32_t without_constants(const vir::Function *f, uint32_t v, uint64_t *offset)
{
    int64_t k = 0;

    while (
        (f->insns[v].op == vir::Op::Add || f->insns[v].op == vir::Op::Ptradd) &&
        integer_constant(f, f->insns[v].b, &k)) {
        *offset += static_cast<uint64_t>(k);
        v = f->insns[v].a;
    }
    return v;
}

bool is_readable(const vir::Function *f, uint32_t v, uint64_t bytes)
{
    uint64_t sum = 0, size = 0;
    uint32_t slot = 0;
    int64_t offset = 0;

    v = without_constants(f, v, &sum);
    if (slot_address(f, v, &slot, &offset)) {
        sum += static_cast<uint64_t>(offset);
        size = f->slot[slot].size;
    } else if (f->insns[v].op == vir::Op::Param) {
        size = f->insns[v].c;
    }
    return bytes && bytes <= size && sum <= size - bytes;
}

bool memset_zero_length(const vir::Function *f, const vir::Insn *in,
                        int64_t *length)
{
    int64_t byte = 0;

    return in->op == vir::Op::Memset &&
           vir::alias::integer_constant(f, in->b, &byte) && !byte &&
           vir::alias::integer_constant(f, in->c, length) && *length > 0;
}

bool slot_access(const vir::Function *f, const vir::Insn *in,
                 vir::alias::SlotRange *range)
{
    int64_t length = 0;

    if (!vir::alias::slot_address(f, in->a, &range->slot, &range->offset))
        return false;
    if (in->op == vir::Op::Load || in->op == vir::Op::Store) {
        range->size = vir::alias::access_bytes(f, in);
        return true;
    }
    if (vir::alias::memset_zero_length(f, in, &length)) {
        range->size = static_cast<uint64_t>(length);
        return true;
    }
    return false;
}

bool memcpy_length(const vir::Function *f, const vir::Insn *in, int64_t *length)
{
    return in->op == vir::Op::Memcpy && !vir::is_volatile(*in) &&
           vir::alias::integer_constant(f, in->c, length) && *length > 0;
}

void slots_escaping(const vir::Function *f, uint8_t *escaped,
                    bool copies_followed)
{
    auto *g = const_cast<vir::Function *>(
        f); /* const_cast: the iterator only reads */
    int64_t length = 0;

    if (!f->slot_count)
        return;
    memset(escaped, 0, f->slot_count);
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn *in = &g->insns[i];
        bool address_only = in->op == vir::Op::Load ||
                            in->op == vir::Op::Store ||
                            vir::alias::memset_zero_length(f, in, &length);
        const bool copy =
            copies_followed && vir::alias::memcpy_length(f, in, &length);

        vir::value_operands_each(g, in, [&](uint32_t v, uint32_t position) {
            if (v < f->insn_count && f->insns[v].op == vir::Op::Slotaddr &&
                f->insns[v].a < f->slot_count &&
                !(address_only && position == 0) && !(copy && position <= 1))
                escaped[f->insns[v].a] = 1;
        });
    }
}

const uint8_t *slots_escaping(const vir::Function *f)
{
    thread_local uint8_t *escaped;

    if (!escaped)
        escaped = static_cast<uint8_t *>(
            port::vreserve(vir::MAX_SLOT, "vir: escaping slots"));
    slots_escaping(f, escaped);
    return escaped;
}

bool may_write(vir::Op op)
{
    return (vir::opcode_info(op).effects &
            (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA)) ||
           op == vir::Op::Barrier || op == vir::Op::VaArg ||
           op == vir::Op::VaStart;
}

/* the value that pointer v is an offset from; 0: too many additions */
static uint32_t pointer_base(const vir::Function *f, uint32_t v)
{
    for (uint32_t depth = 0; depth < 16; depth++) {
        if (f->insns[v].op != vir::Op::Ptradd)
            return v;
        v = f->insns[v].a;
    }
    return 0;
}

/* operand `position` of in is only accessed through, offset from, or compared for equality, which
   gives nobody the address */
static bool address_is_kept(const vir::Insn &in, uint32_t position)
{
    if (in.op == vir::Op::Memcpy)
        return position <= 1;
    if (in.op == vir::Op::Icmp)
        return (in.flags & 15) <= 1;
    return position == 0 &&
           (in.op == vir::Op::Load || in.op == vir::Op::Store ||
            in.op == vir::Op::Memset || in.op == vir::Op::Ptradd);
}

/* in is the call `memcpy(a, b, n)` or memset that a pass made, whose result nothing has */
static bool is_library_fill(const vir::Function *f,
                            const vir::PassContext *context,
                            const vir::Insn &in)
{
    if (!context || in.op != vir::Op::Call || in.type != vir::Type::Void)
        return false;
    const vir::LibraryFunction called =
        vir::library_function_called(f, context, in);
    return called == vir::LibraryFunction::Memcpy ||
           called == vir::LibraryFunction::Memmove ||
           called == vir::LibraryFunction::Memset;
}

Pointers pointers_describe(const vir::Function *f,
                           const vir::PassContext *context)
{
    thread_local uint8_t *exposed;
    Pointers pointers{.f = f, .context = context};
    const vir::Block &entry = f->blocks[0];
    uint32_t result = 0;

    if (!exposed)
        exposed = static_cast<uint8_t *>(
            port::vreserve(vir::MAX_SLOT, "vir: exposed slots"));
    memset(exposed, 0, f->slot_count);
    pointers.exposed = exposed;
    for (uint32_t v = entry.first; v < entry.first + entry.insn_count; v++)
        if (f->insns[v].op == vir::Op::Param && f->insns[v].a == 0xffff &&
            f->insns[v].type == vir::Type::Ptr)
            result = v;
    if (!result && !f->slot_count)
        return pointers;
    auto *g = const_cast<vir::Function *>(
        f); /* const_cast: the iterator only reads */
    bool result_escapes = false;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        bool asked = false, fills = false;

        vir::OperandIterator it = vir::operand_iterator(g, &g->insns[i], false);
        for (const uint32_t *p = nullptr;
             (p = vir::operand_iterator_next(&it));) {
            if (f->insns[*p].type != vir::Type::Ptr ||
                address_is_kept(f->insns[i], it.pos))
                continue;
            const uint32_t base = pointer_base(f, *p);
            const bool is_slot = f->insns[base].op == vir::Op::Slotaddr;
            if (base && base != result && !is_slot)
                continue;
            if (!asked)
                fills = is_library_fill(f, context, f->insns[i]);
            asked = true;
            if (fills)
                continue;
            if (!base)
                memset(exposed, 1, f->slot_count);
            else if (is_slot)
                exposed[f->insns[base].a] = 1;
            result_escapes = result_escapes || !is_slot || !base;
        }
    }
    if (!result_escapes)
        pointers.result = result;
    return pointers;
}

/* x and y, two symaddrs, are addresses in two variables */
static bool symbols_distinct(const Pointers &pointers, const vir::Insn &x,
                             const vir::Insn &y)
{
    const vir::PassContext *context = pointers.context;

    return x.a != y.a && context && context->symbol_owns_storage &&
           context->symbol_owns_storage(context->symbol_data, x.a) &&
           context->symbol_owns_storage(context->symbol_data, y.a);
}

bool slots_overlaid(const vir::Function *f, uint32_t a, uint32_t b)
{
    const vir::Slot &x = f->slot[a], &y = f->slot[b];

    return x.hint != INT64_MIN && y.hint != INT64_MIN &&
           x.hint < y.hint + static_cast<int64_t>(y.size) &&
           y.hint < x.hint + static_cast<int64_t>(x.size);
}

bool is_memory_argument(const vir::Function *f, uint32_t v)
{
    const vir::Insn &in = f->insns[v];
    return in.op == vir::Op::Param && in.a != vir::GROUP_RESULT &&
           vir::group_kind(f->extra[f->signature + 3 + 2 * in.a]) ==
               vir::VirGroupMem;
}

bool pointers_distinct(const Pointers &pointers, uint32_t a, uint32_t b)
{
    const vir::Function *f = pointers.f;

    a = pointer_base(f, a);
    b = pointer_base(f, b);
    if (!a || !b || a == b)
        return false;
    if (a == pointers.result || b == pointers.result)
        return true;
    /* (nothing writes an instruction's constant words) */
    if (f->insns[a].op == vir::Op::Data || f->insns[b].op == vir::Op::Data)
        return true;
    if (f->insns[a].op == vir::Op::Symaddr &&
        f->insns[b].op == vir::Op::Symaddr)
        return symbols_distinct(pointers, f->insns[a], f->insns[b]);
    if ((f->insns[a].op == vir::Op::Symaddr && is_memory_argument(f, b)) ||
        (f->insns[b].op == vir::Op::Symaddr && is_memory_argument(f, a)))
        return true;
    if (f->insns[a].op != vir::Op::Slotaddr)
        std::swap(a, b);
    if (f->insns[a].op != vir::Op::Slotaddr)
        return false;
    const vir::Insn &other = f->insns[b];
    if (other.op == vir::Op::Slotaddr)
        return !slots_overlaid(f, other.a, f->insns[a].a) &&
               other.a != f->insns[a].a;
    return other.op == vir::Op::Param || other.op == vir::Op::Symaddr ||
           !pointers.exposed[f->insns[a].a];
}

bool compares_frame_address(const Pointers &pointers, const vir::Insn &in)
{
    const vir::Function *f = pointers.f;

    if (in.op != vir::Op::Icmp || (in.flags & 15) > 1 ||
        f->insns[in.a].type != vir::Type::Ptr)
        return false;
    uint32_t a = pointer_base(f, in.a), b = pointer_base(f, in.b);
    if (f->insns[a].op != vir::Op::Slotaddr)
        std::swap(a, b);
    const vir::Op other = f->insns[b].op;
    /* (a number: an address too far from the slot may wrap to it) */
    if (b < f->constant_count && other != vir::Op::Slotaddr &&
        other != vir::Op::Symaddr)
        return false;
    return f->insns[a].op == vir::Op::Slotaddr &&
           !pointers.exposed[f->insns[a].a] &&
           pointers_distinct(pointers, a, b);
}

/* access `other` does not fit into the variable of `variable`, a scalar's */
static bool is_outside_variable(const Pointers &pointers, Access variable,
                                Access other)
{
    const vir::Function *f = pointers.f;
    const vir::PassContext *context = pointers.context;
    const uint32_t from = pointer_base(f, variable.address);
    auto sum = static_cast<uint64_t>(other.offset);
    const uint32_t p = without_constants(f, other.address, &sum);

    if (f->insns[from].op != vir::Op::Symaddr ||
        f->insns[pointer_base(f, p)].op == vir::Op::Symaddr || !other.bytes ||
        !context || !context->symbol_size || !context->symbol_owns_storage ||
        !context->symbol_owns_storage(context->symbol_data, f->insns[from].a))
        return false;
    const auto size = static_cast<int64_t>(
        context->symbol_size(context->symbol_data, f->insns[from].a));
    const auto offset = static_cast<int64_t>(sum);
    if (!size)
        return false;
    if (other.bytes > size)
        return true;
    /* (the address of a sum may be one that a pass has made: outside of any object) */
    return !context->pointers_wrap &&
           (f->insns[p].op == vir::Op::Load ||
            f->insns[p].op == vir::Op::Param) &&
           (offset > size - other.bytes || offset < -size);
}

bool accesses_distinct(const Pointers &pointers, Access a, Access b)
{
    return pointers_distinct(pointers, a.address, b.address) ||
           is_outside_variable(pointers, a, b) ||
           is_outside_variable(pointers, b, a);
}

bool accesses_distinct(const Pointers &pointers, const vir::Insn &a,
                       const vir::Insn &b)
{
    return accesses_distinct(
        pointers, {.address = a.a, .bytes = access_bytes(pointers.f, &a)},
        {.address = b.a, .bytes = access_bytes(pointers.f, &b)});
}

bool slot_may_be_written(const vir::Function *f, const uint8_t *escaped,
                         const vir::Insn *w, const vir::alias::SlotRange &r)
{
    vir::alias::SlotRange wr{};

    if (!may_write(w->op))
        return false;
    if (vir::alias::slot_access(f, w, &wr))
        return vir::alias::overlap(wr, r);
    if (!escaped[r.slot])
        return false;
    if (w->op != vir::Op::Store && w->op != vir::Op::Memcpy &&
        w->op != vir::Op::Memset)
        return true;
    /* (a pointer from outside, a global, another slot: not this one) */
    const uint32_t base = pointer_base(f, w->a);
    if (!base)
        return true;
    const vir::Insn &from = f->insns[base];
    if (from.op == vir::Op::Slotaddr)
        return from.a == r.slot;
    return from.op != vir::Op::Param && from.op != vir::Op::Symaddr;
}

} // namespace vir::alias
