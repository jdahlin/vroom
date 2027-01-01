/*
 * branch-prediction.cpp: which way a branch goes, guessed from the code alone (include/vir/branch-prediction.h).
 *
 * What the source says (`likely`) and a cold block decide.  Else each of these rules that holds is evidence:
 *
 *  - a pointer is not null, and not equal to another pointer, unless that is the address of an object by its name: a
 *    test for a type or for a shared object, which mostly finds it;
 *  - a number is not negative, and not equal to another number, unless that is 0 or 1 or both are fields of a few bits;
 *  - a count in memory that was just brought down by one has not reached zero: the last reference goes once;
 *  - a way that returns a null pointer or a negative number reports an error, which is rare;
 *  - a way that only returns a constant (`return 0`, `return &empty`), where the function returns something it
 *    computed elsewhere, had nothing to do, which is the rarer case;
 *  - a way that calls a function, or that returns, is taken less often than the one that goes on; but that the other
 *    way calls says nothing beside one that had nothing to do: the calls are then what the function is for.
 *
 * The rules are Ball and Larus's ("Branch Prediction for Free", PLDI 1993), their chances GCC's (predict.def,
 * measured on SPEC), and several that hold are combined as Wu and Larus do ("Static Branch Frequency and Program
 * Profile Analysis", MICRO 1994): p q / (p q + (1 - p) (1 - q)).  The numbers are integers, the same on every
 * host.  Loops are left to the caller: vir/block-frequency.cpp knows them.
 */
#include "vir-internal.h"
#include "vir/alias.h"
#include "vir/branch-prediction.h"

namespace vir
{

namespace
{

/* the chances, in parts of CHANCE_ONE, that a rule is right */
constexpr uint32_t EXPECTED = 1014;        /* the source's word: GCC's 99 % */
constexpr uint32_t POINTER = 717;          /* 70 % */
constexpr uint32_t NOT_NEGATIVE = 655;     /* 64 % */
constexpr uint32_t NOT_EQUAL = 676;        /* 66 % */
constexpr uint32_t COUNT_LEFT = 932;       /* 91 % */
constexpr uint32_t NULL_RETURN = 932;      /* 91 % */
constexpr uint32_t NEGATIVE_RETURN = 1004; /* 98 % */
constexpr uint32_t CONSTANT_RETURN = 666;  /* 65 % */
constexpr uint32_t CALL = 686;             /* 67 % */
constexpr uint32_t RETURN = 676;           /* 66 % */

/* a way that only jumps on is followed over so many blocks to a return */
constexpr uint32_t JUMPS_MAX = 3;

uint32_t combine(uint32_t p, uint32_t q)
{
    const uint32_t both = p * q, neither = (CHANCE_ONE - p) * (CHANCE_ONE - q);

    return static_cast<uint32_t>(uint64_t{both} * CHANCE_ONE /
                                 (uint64_t{both} + neither));
}

bool is_pointer(const vir::Function *f, uint32_t v)
{
    return f->insns[v].type == vir::Type::Ptr || f->insns[v].op == vir::Op::P2i;
}

/* the same value each time: a number, or an address the linker knows */
bool is_always_same(const vir::Function *f, uint32_t v)
{
    const vir::Insn &in = f->insns[v];
    int64_t number = 0;

    if (vir::alias::signed_constant(f, v, &number) ||
        in.op == vir::Op::Fconst || in.op == vir::Op::Symaddr)
        return true;
    return in.op == vir::Op::Ptradd &&
           vir::alias::signed_constant(f, in.b, &number) &&
           is_always_same(f, in.a);
}

/* v is a field of a few bits, a kind or a state: one of so few values that two of them are often the same */
bool is_small_field(const vir::Function *f, uint32_t v)
{
    constexpr int64_t most = 15;
    const vir::Insn &in = f->insns[v];
    int64_t mask = 0;

    return in.op == vir::Op::And &&
           vir::alias::signed_constant(f, in.b, &mask) && mask >= 0 &&
           mask <= most;
}

/* the chance that the two sides of `test`, a comparison for equality, differ; `bound`: the right one's number, or null */
uint32_t differ_chance(const vir::Function *f, const vir::Insn &test,
                       const int64_t *bound)
{
    /* (the result of a comparison, of which nothing is known) */
    const vir::Op made = f->insns[test.a].op;
    if (made == vir::Op::Icmp || made == vir::Op::Fcmp)
        return CHANCE_ONE / 2;
    /* (which object it is, and the usual one is asked for: a type, an empty list) */
    if (!bound && (is_always_same(f, test.a) || is_always_same(f, test.b)))
        return CHANCE_ONE / 2;
    if (!bound && is_small_field(f, test.a) && is_small_field(f, test.b))
        return CHANCE_ONE / 2;
    if (is_pointer(f, test.a))
        return !bound || !*bound ? POINTER : CHANCE_ONE / 2;
    /* (0 and 1: most likely a boolean too) */
    return bound && (*bound == 0 || *bound == 1) ? CHANCE_ONE / 2 : NOT_EQUAL;
}

/* v is what block b has just written over the integer it read there, less one: a count, of references or of what is left */
bool is_counted_down(const vir::Function *f, uint32_t b, uint32_t v)
{
    const vir::Insn &less = f->insns[v];
    const vir::Block &k = f->blocks[b];
    int64_t step = 0;

    if ((less.op != vir::Op::Sub && less.op != vir::Op::Add) ||
        !vir::alias::signed_constant(f, less.b, &step) ||
        step != (less.op == vir::Op::Sub ? 1 : -1))
        return false;
    /* (an int may be read as 64 bits) */
    const vir::Insn *read = &f->insns[less.a];
    if (read->op == vir::Op::Trunc)
        read = &f->insns[read->a];
    if (read->op != vir::Op::Load)
        return false;
    for (uint32_t i = k.first; i < k.first + k.insn_count; i++)
        if (f->insns[i].op == vir::Op::Store && f->insns[i].b == v &&
            f->insns[i].a == read->a)
            return true;
    return false;
}

/* the chance that the condition of `out`, the end of block b, is not zero */
uint32_t condition_chance(const vir::Function *f, uint32_t b,
                          const vir::Insn &out)
{
    const vir::Insn &test = f->insns[out.a];
    int64_t bound = 0;

    if (is_counted_down(f, b, out.a))
        return COUNT_LEFT;
    if (test.op != vir::Op::Icmp)
        return CHANCE_ONE / 2;
    const bool is_bound = vir::alias::signed_constant(f, test.b, &bound);
    const auto condition = static_cast<vir::IntCondition>(test.flags & 15);
    if (condition == vir::IntCondition::Eq ||
        condition == vir::IntCondition::Ne) {
        const uint32_t differ =
            is_bound && !bound && is_counted_down(f, b, test.a)
                ? COUNT_LEFT
                : differ_chance(f, test, is_bound ? &bound : nullptr);
        return condition == vir::IntCondition::Ne ? differ
                                                  : CHANCE_ONE - differ;
    }
    if (!is_bound)
        return CHANCE_ONE / 2;
    switch (condition) {
    case vir::IntCondition::Slt:
    case vir::IntCondition::Sle:
        return bound >= -1 && bound <= 1 ? CHANCE_ONE - NOT_NEGATIVE
                                         : CHANCE_ONE / 2;
    case vir::IntCondition::Sgt:
    case vir::IntCondition::Sge:
        return bound >= -1 && bound <= 1 ? NOT_NEGATIVE : CHANCE_ONE / 2;
    default:
        return CHANCE_ONE / 2;
    }
}

struct Way {
    bool calls = false, stores = false, returns = false;
    uint32_t error =
        0; /* the chance that a way that returns this is not taken; 0: nothing known */
};

/* what the way from b to block `to` does, as far as it is this branch's alone */
Way way_look(const vir::Function *f, uint32_t to, bool vary)
{
    Way way;
    uint32_t passed =
        0; /* what the jump to `to` hands it, in f->extra; 0: none known */

    for (uint32_t n = 0; n < JUMPS_MAX; n++) {
        const vir::Block &k = f->blocks[to];
        /* (where other ways come in, only what is returned there tells of this one) */
        const bool alone = k.predecessor_count == 1;
        if (!alone && k.insn_count - k.parameter_count != 1)
            break;
        for (uint32_t i = k.first; alone && i < k.first + k.insn_count; i++)
            switch (f->insns[i].op) {
            case vir::Op::Call:
                way.calls = true;
                break;
            case vir::Op::Store:
                way.stores = true;
                break;
            default:
                break;
            }
        const vir::Insn &last = f->insns[vir::block_terminator(f, to)];
        if (last.op == vir::Op::Ret) {
            way.returns = true;
            uint32_t value = f->extra[last.c] ? f->extra[last.c + 1] : 0;
            int64_t number = 0;
            if (passed && value >= k.first &&
                value < k.first + k.parameter_count)
                value = f->extra[passed + value - k.first];
            if (value && vir::alias::signed_constant(f, value, &number)) {
                if (f->insns[value].type == vir::Type::Ptr && !number)
                    way.error = NULL_RETURN;
                else if (f->insns[value].type != vir::Type::Ptr && number < 0)
                    way.error = NEGATIVE_RETURN;
            }
            if (value && vary && !way.error && !way.calls && !way.stores &&
                is_always_same(f, value))
                way.error = CONSTANT_RETURN;
            break;
        }
        if (last.op != vir::Op::Br)
            break;
        passed = last.c;
        to = last.a;
    }
    return way;
}

} // namespace

bool returns_vary(const vir::Function *f)
{
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];
        const uint32_t t = vir::block_terminator(f, b);
        if (!t || f->insns[t].op != vir::Op::Ret || !f->extra[f->insns[t].c])
            continue;
        const uint32_t value = f->extra[f->insns[t].c + 1];
        if (value < k.first || value >= k.first + k.parameter_count) {
            if (!is_always_same(f, value))
                return true;
            continue;
        }
        for (uint32_t i = 0; i < k.predecessor_count; i++) {
            const vir::Insn &from = f->insns[vir::block_terminator(
                f, f->extra[k.predecessor_first + i])];
            if (from.op != vir::Op::Br ||
                !is_always_same(f, f->extra[from.c + value - k.first]))
                return true;
        }
    }
    return false;
}

uint32_t branch_chance(const vir::Function *f, uint32_t b, bool vary)
{
    const vir::Insn &out = f->insns[vir::block_terminator(f, b)];
    const bool first_cold = f->blocks[out.b].flags & vir::VirBlockFlagCold,
               second_cold = f->blocks[out.c].flags & vir::VirBlockFlagCold;

    if (out.flags & vir::VirInsnFlagLikely)
        return EXPECTED;
    if (out.flags & vir::VirInsnFlagUnlikely)
        return CHANCE_ONE - EXPECTED;
    if (first_cold != second_cold)
        return first_cold ? CHANCE_ONE - EXPECTED : EXPECTED;
    uint32_t chance = condition_chance(f, b, out);
    const Way first = way_look(f, out.b, vary),
              second = way_look(f, out.c, vary);
    if (first.error != second.error)
        chance = first.error > second.error
                     ? combine(chance, CHANCE_ONE - first.error)
                     : combine(chance, second.error);
    if (first.calls != second.calls && first.error != CONSTANT_RETURN &&
        second.error != CONSTANT_RETURN)
        chance = combine(chance, first.calls ? CHANCE_ONE - CALL : CALL);
    if (first.returns != second.returns)
        chance = combine(chance, first.returns ? CHANCE_ONE - RETURN : RETURN);
    return chance;
}

} // namespace vir
