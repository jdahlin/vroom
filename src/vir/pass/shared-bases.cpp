/*
 * shared-bases (from -O1, arm64): accesses side by side through one index share the sum of the base and the
 * index, and each has its own offset.
 *
 *     p = ptradd b, i;  load p               t = ptradd b, i;  load t
 *     j = add i, 8                     =>    q = ptradd t, 8;  load q
 *     q = ptradd b, j;  load q
 *
 * arm64 addresses a register and an index, or a register and an offset, but not all three: a second round
 * of an unrolled loop costs an addition for its index, or one for its address where that is read twice.
 * With a register for the sum, every access but that addition is free, and two side by side may become one
 * ldp or stp (arch/a64/codegen/pairs.cpp).  x86-64 has the three in one address (address-offsets).
 *
 * The index is looked through: additions of constants, and the scale in front of them or behind.  What it
 * starts from, its root, decides together for all the bases that it is added to, since they share the
 * additions: a sum for each base must not cost more than the instructions that nothing reads any more.
 *
 * Within a block.  Scratch: f->scratch per value, how often it is read.
 */
#include "../vir-internal.h"
#include "common/checked-arithmetic.h"
#include "common/vector.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/target-traits.h"

namespace vir
{

namespace
{

/* the accesses looked at in a block, and the instructions that an address goes through */
constexpr uint32_t ACCESSES_MAX = 128, CHAIN_MAX = 16;
constexpr uint32_t NO_GROUP = UINT32_MAX;

/* base + root * scale + offset */
struct IndexedAddress {
    uint32_t base = 0, root = 0;
    int64_t scale = 1, offset = 0;

    bool shares_sum(const IndexedAddress &other) const
    {
        return base == other.base && root == other.root && scale == other.scale;
    }
};

struct Access {
    uint32_t insn = 0, group = NO_GROUP;
    IndexedAddress address;
};

/* accesses that share a sum */
struct Group {
    IndexedAddress address;
    uint32_t count = 0;
    bool has_offsets = false, /* two of them differ */
        fits = true,          /* an access has room for each */
        is_made = false;
    uint32_t sum = 0; /* once it is made */
};

class SharedBases
{
  public:
    SharedBases(vir::Function *function, uint32_t *use_counts)
        : f(function), uses(use_counts)
    {
    }

    /* the groups of block b worth a sum; false: none */
    bool block_find(uint32_t b)
    {
        block = f->blocks[b];
        accesses.clear();
        groups.clear();
        const uint32_t end = block.first + block.insn_count;
        for (uint32_t v = block.first;
             v < end && accesses.size() < ACCESSES_MAX; v++) {
            Access access = {.insn = v};
            const vir::Insn &in = f->insns[v];
            if ((in.op == vir::Op::Load || in.op == vir::Op::Store) &&
                address_take_apart(in.a, &access.address))
                access_add(access);
        }
        bool found = false;
        for (uint32_t g = 0; g < groups.size(); g++)
            if (is_first_of_root(g) && root_pays(groups[g].address.root)) {
                root_take(groups[g].address.root);
                found = true;
            }
        return found;
    }

    /* the block b again, with a sum in front of the first access of each group */
    void block_make(vir::Editor &ed, uint32_t b)
    {
        uint32_t next = 0;

        ed.block_restart(b);
        for (uint32_t v = block.first; v < block.first + block.insn_count;
             v++) {
            if (next >= accesses.size() || accesses[next].insn != v) {
                ed.copy(v);
                continue;
            }
            const Access &access = accesses[next++];
            Group &group = groups[access.group];
            if (!group.is_made) {
                ed.copy(v);
                continue;
            }
            if (!group.sum)
                group.sum = sum_make(ed, group.address, v);
            uint32_t address = group.sum;
            if (access.address.offset)
                address = address_past(ed, address, access.address.offset, v);
            f->insns[ed.copy(v)].a = address;
        }
    }

  private:
    vir::Function *f;
    uint32_t *uses;
    vir::Block block{};
    common::vector<Access> accesses;
    common::vector<Group> groups;

    bool is_in_block(uint32_t v) const
    {
        return v >= block.first + block.parameter_count &&
               v < block.first + block.insn_count;
    }

    /* v is a constant of 64 bits */
    bool constant_get(uint32_t v, int64_t *k) const
    {
        const vir::Insn &in = f->insns[v];

        if (v >= f->constant_count || in.op != vir::Op::Iconst ||
            in.type != vir::Type::I64)
            return false;
        *k = static_cast<int64_t>(static_cast<uint64_t>(in.b) |
                                  static_cast<uint64_t>(in.c) << 32);
        return true;
    }

    /* k * scale more in the offset */
    static bool offset_add(IndexedAddress *address, int64_t k)
    {
        int64_t bytes = 0;

        return common::checked_multiply(k, address->scale, &bytes) &&
               common::checked_add(address->offset, bytes, &address->offset);
    }

    /* the value under the additions of constants to pointer v, which go into the offset */
    bool pointer_strip(uint32_t *v, IndexedAddress *address) const
    {
        int64_t k = 0;

        for (uint32_t i = 0; i < CHAIN_MAX && is_in_block(*v) &&
                             f->insns[*v].op == vir::Op::Ptradd &&
                             constant_get(f->insns[*v].b, &k);
             i++) {
            if (!offset_add(address, k))
                return false;
            *v = f->insns[*v].a;
        }
        return true;
    }

    /* v is the sum of a pointer and an index, made in this block */
    bool address_take_apart(uint32_t v, IndexedAddress *address) const
    {
        int64_t k = 0;

        if (!pointer_strip(&v, address) || !is_in_block(v) ||
            f->insns[v].op != vir::Op::Ptradd)
            return false;
        uint32_t base = f->insns[v].a, index = f->insns[v].b;
        if (!pointer_strip(&base, address))
            return false;
        for (uint32_t i = 0; i < CHAIN_MAX && is_in_block(index); i++) {
            const vir::Insn &in = f->insns[index];
            const bool is_sum = in.op == vir::Op::Add,
                       is_product = in.op == vir::Op::Mul,
                       is_shift = in.op == vir::Op::Shl;
            if (in.type != vir::Type::I64 ||
                (!is_sum && !is_product && !is_shift) ||
                !constant_get(in.b, &k))
                break;
            if (is_shift && (k < 0 || k > 16))
                break;
            if (is_shift)
                k = int64_t{1} << k;
            if (is_sum) {
                if (!offset_add(address, k))
                    return false;
            } else if (!common::checked_multiply(address->scale, k,
                                                 &address->scale)) {
                return false;
            }
            index = in.a;
        }
        address->base = base;
        address->root = index;
        /* (a power of two is a shift in the sum) */
        return index >= f->constant_count && address->scale > 0 &&
               !(address->scale & (address->scale - 1));
    }

    /* the access v has room for offset k */
    bool offset_fits(uint32_t v, int64_t k) const
    {
        const vir::Insn &in = f->insns[v];
        vir::Type type = in.type;

        if (in.op == vir::Op::Store)
            type = f->insns[in.b].type;
        int64_t size = int64_t{1} << vir::insn_width_log2(in.flags);
        if (vir::type_is_vector(type))
            size = 16;
        return (k >= -256 && k < 256) ||
               (k >= 0 && !(k % size) && k / size < 4096);
    }

    void access_add(Access access)
    {
        uint32_t g = 0;

        while (g < groups.size() &&
               !groups[g].address.shares_sum(access.address))
            g++;
        if (g == groups.size())
            groups.push_back({.address = access.address});
        Group &group = groups[g];
        group.count++;
        group.has_offsets =
            group.has_offsets || group.address.offset != access.address.offset;
        group.fits =
            group.fits && offset_fits(access.insn, access.address.offset);
        access.group = g;
        accesses.push_back(access);
    }

    bool is_candidate(const Group &group, uint32_t root) const
    {
        return group.address.root == root && group.has_offsets && group.fits;
    }
    bool is_first_of_root(uint32_t g) const
    {
        for (uint32_t i = 0; i < g; i++)
            if (groups[i].address.root == groups[g].address.root)
                return false;
        return true;
    }
    void root_take(uint32_t root)
    {
        for (Group &group : groups)
            group.is_made = group.is_made || is_candidate(group, root);
    }

    /* one reader of v less: what nothing reads then goes, with what it reads.  The instructions
       saved; log has the values to count again */
    uint32_t reader_remove(uint32_t v, bool by_access,
                           common::vector<uint32_t> *log)
    {
        uint32_t saved = 0;

        for (uint32_t depth = 0; is_in_block(v); depth++) {
            const vir::Insn &in = f->insns[v];
            const bool is_pointer = in.op == vir::Op::Ptradd;
            if (!is_pointer && in.op != vir::Op::Add && in.op != vir::Op::Mul &&
                in.op != vir::Op::Shl)
                break;
            const bool had_one = uses[v] == 1 && !is_logged(*log, v);
            uses[v]--;
            log->push_back(v);
            if (uses[v])
                break;
            /* (an address that one access reads, and a scale that one sum reads, are part of them) */
            const bool is_scale =
                in.op == vir::Op::Mul || in.op == vir::Op::Shl;
            if (!(had_one && (is_scale || (is_pointer && by_access && !depth))))
                saved++;
            int64_t k = 0;
            if (is_pointer && !constant_get(in.b, &k)) {
                saved += reader_remove(in.b, false, log);
            }
            v = in.a;
        }
        return saved;
    }
    static bool is_logged(const common::vector<uint32_t> &log, uint32_t v)
    {
        for (const uint32_t other : log)
            if (other == v)
                return true;
        return false;
    }

    /* the sums for root cost no more than what they save, and change something */
    bool root_pays(uint32_t root)
    {
        uint32_t cost = 0, saved = 0;
        bool has_indexed = false; /* an access that could not be in a pair */
        common::vector<uint32_t> log;

        for (const Group &group : groups)
            cost += is_candidate(group, root);
        if (!cost)
            return false;
        for (const Access &access : accesses) {
            if (!is_candidate(groups[access.group], root))
                continue;
            const uint32_t address = f->insns[access.insn].a;
            int64_t k = 0;
            has_indexed = has_indexed ||
                          (uses[address] == 1 && !is_logged(log, address) &&
                           !constant_get(f->insns[address].b, &k));
            saved += reader_remove(address, true, &log);
        }
        for (const uint32_t v : log)
            uses[v]++;
        return saved > cost || (saved == cost && has_indexed);
    }

    uint32_t sum_make(vir::Editor &ed, const IndexedAddress &address,
                      uint32_t at) const
    {
        uint32_t index = address.root;

        if (address.scale != 1) {
            const uint32_t scale =
                ed.insert({.op = vir::Op::Iconst,
                           .type = vir::Type::I64,
                           .b = static_cast<uint32_t>(address.scale),
                           .c = static_cast<uint32_t>(
                               static_cast<uint64_t>(address.scale) >> 32)},
                          at);
            index = ed.insert({.op = vir::Op::Mul,
                               .type = vir::Type::I64,
                               .a = index,
                               .b = scale},
                              at);
        }
        return ed.insert({.op = vir::Op::Ptradd,
                          .type = vir::Type::Ptr,
                          .a = address.base,
                          .b = index},
                         at);
    }
};

} // namespace

bool shared_bases_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!vir::target_traits(f).offset_or_index)
        return false;
    vir::uses_count(f, f->scratch);
    SharedBases bases(f, f->scratch);
    const uint32_t blocks = f->block_count;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < blocks; b++)
        if (bases.block_find(b))
            bases.block_make(ed, b);
    if (!ed.changes)
        return false;
    ctx->changes += ed.changes;
    if (ed.finish())
        vir::dead_values_remove(f);
    return true;
}

} // namespace vir
