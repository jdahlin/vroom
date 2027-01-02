/*
 * constant-questions (every level): what isconst and objsize still ask is answered by what is not
 * known.
 *
 *     v3:i32 = isconst v1                      (0)
 *     v4:i64 = objsize v2, 0            =>     (-1)
 *     v5:i64 = objsize v2, 1                   (0)
 *
 * __builtin_constant_p and __builtin_object_size ask about a parameter what only a caller knows.
 * So the answer waits until the call is inlined: the simplifier gives the one that is known, and
 * this pass, behind the passes that could find a constant, the other.  It does not run on a
 * function that is optimized to be inlined, which would answer before the caller is known.
 * LLVM's lower-constant-intrinsics.
 */
#include <algorithm>
#include <optional>

#include "common/checked-arithmetic.h"
#include "../vir-internal.h"
#include "block-snapshot.h"
#include "library-calls.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* the instructions that an address is followed back through */
constexpr uint32_t DEPTH_MOST = 8;

struct Object {
    const vir::Function *f = nullptr;
    const vir::SimplifyHost *host = nullptr;
    const vir::PassContext *context = nullptr; /* null: no allocation */
    bool least = false;
    bool has_blocks = false; /* the snapshot has f's: a block parameter's too */

    std::optional<uint64_t> bytes_from(uint32_t address, int64_t offset,
                                       uint32_t depth) const;
    std::optional<uint64_t> allocated(const vir::Insn &call) const;
    std::optional<uint64_t> passed(uint32_t parameter, int64_t offset,
                                   uint32_t depth) const;
    std::optional<uint64_t> of_both(std::optional<uint64_t> a,
                                    std::optional<uint64_t> b) const
    {
        if (!a || !b)
            return {};
        return least ? std::min(*a, *b) : std::max(*a, *b);
    }
};

std::optional<int64_t> integer_of(const vir::Insn &in)
{
    if (in.op != vir::Op::Iconst)
        return {};
    return static_cast<int64_t>(uint64_t{in.c} << 32 | in.b);
}

/* the bytes that are left of an object of `size` from `offset` on: none outside it */
uint64_t bytes_left(uint64_t size, int64_t offset)
{
    if (offset < 0 || static_cast<uint64_t>(offset) > size)
        return 0;
    return size - static_cast<uint64_t>(offset);
}

/* what malloc, calloc or a new-expression gives when it succeeds */
std::optional<uint64_t> Object::allocated(const vir::Insn &call) const
{
    if (!context)
        return {};
    const vir::LibraryFunction function =
        vir::library_function_called(f, context, call);
    if (!is_allocation(function))
        return {};
    /* (the count, then the arguments) */
    const uint32_t *list = &f->extra[call.c];
    const uint32_t wanted =
        function == vir::LibraryFunction::Calloc ? uint32_t{2} : uint32_t{1};
    if (list[0] < wanted)
        return {};
    const auto first = integer_of(f->insns[list[1]]);
    if (!first || *first < 0)
        return {};
    if (function != vir::LibraryFunction::Calloc)
        return static_cast<uint64_t>(*first);
    const auto each = integer_of(f->insns[list[2]]);
    uint64_t bytes = 0;
    if (!each || *each < 0 ||
        !common::checked_multiply(static_cast<uint64_t>(*first),
                                  static_cast<uint64_t>(*each), &bytes))
        return {};
    return bytes;
}

/* ... from the address that each predecessor passes */
std::optional<uint64_t> Object::passed(uint32_t parameter, int64_t offset,
                                       uint32_t depth) const
{
    using vir::snapshot::blocks, vir::snapshot::br_argument,
        vir::snapshot::predecessor, vir::snapshot::terminator;
    if (!has_blocks)
        return {};
    const uint32_t b = vir::block_holding(f, parameter);
    std::optional<uint64_t> all;
    for (uint32_t k = 0; k < blocks[b].predecessor_count; k++) {
        const uint32_t from = terminator(f, predecessor(f, b, k));
        if (!from || f->insns[from].op != vir::Op::Br)
            return {};
        const auto one =
            bytes_from(br_argument(f, from, parameter - blocks[b].first),
                       offset, depth - 1);
        all = k ? of_both(all, one) : one;
        if (!all)
            return {};
    }
    return all;
}

std::optional<uint64_t> Object::bytes_from(uint32_t address, int64_t offset,
                                           uint32_t depth) const
{
    const vir::Insn &in = f->insns[address];
    if (!depth)
        return {};
    switch (in.op) {
    case vir::Op::Slotaddr:
        return bytes_left(
            f->slot[in.a].size,
            offset + static_cast<int64_t>(uint64_t{in.c} << 32 | in.b));
    case vir::Op::Symaddr: {
        uint64_t size = 0;
        if (!host || !host->object_size ||
            !host->object_size(host->host, in.a, least, &size))
            return {};
        return bytes_left(
            size, offset + static_cast<int64_t>(uint64_t{in.c} << 32 | in.b));
    }
    case vir::Op::Ptradd: {
        const auto added = integer_of(f->insns[in.b]);
        int64_t sum = 0;
        if (!added || !common::checked_add(offset, *added, &sum))
            return {};
        return bytes_from(in.a, sum, depth - 1);
    }
    case vir::Op::Select:
        return of_both(bytes_from(in.b, offset, depth - 1),
                       bytes_from(in.c, offset, depth - 1));
    case vir::Op::I2p:
        /* (an allocation's result is a number) */
        if (const auto size = allocated(f->insns[in.a]))
            return bytes_left(*size, offset);
        return {};
    case vir::Op::Call:
        if (const auto size = allocated(in))
            return bytes_left(*size, offset);
        return {};
    case vir::Op::Bparam:
        return passed(address, offset, depth);
    default:
        return {};
    }
}

} // namespace

std::optional<uint64_t> object_bytes_known(const vir::Function *f,
                                           const vir::SimplifyHost *host,
                                           const vir::Insn &question)
{
    const Object object = {
        .f = f, .host = host, .least = (question.b & OBJECT_SIZE_LEAST) != 0};
    return object.bytes_from(question.a, 0, DEPTH_MOST);
}

bool constant_questions_run(vir::Function *f, vir::PassContext *ctx)
{
    bool any = false;
    for (uint32_t v = f->constant_count; v < f->insn_count && !any; v++)
        any = f->insns[v].op == vir::Op::Isconst ||
              f->insns[v].op == vir::Op::Objsize;
    if (!any)
        return false;
    if (!vir::cfg_build(f))
        return false;
    vir::snapshot::blocks_save(f);
    Object object = {
        .f = f, .host = ctx->simplify_host, .context = ctx, .has_blocks = true};
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::Insn &in = f->insns[v];
        uint64_t answer = 0;
        if (in.op == vir::Op::Isconst) {
            const vir::Op asked = f->insns[in.a].op;
            answer = asked == vir::Op::Iconst || asked == vir::Op::Fconst;
        } else if (in.op == vir::Op::Objsize) {
            object.least = (in.b & OBJECT_SIZE_LEAST) != 0;
            answer = object.bytes_from(in.a, 0, DEPTH_MOST)
                         .value_or(object.least ? 0 : UINT64_MAX);
        } else {
            continue;
        }
        in = {.op = vir::Op::Iconst,
              .type = in.type,
              .b = static_cast<uint32_t>(answer),
              .c = static_cast<uint32_t>(answer >> 32)};
        ctx->changes++;
    }
    if (!vir::canon(f))
        return false;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
