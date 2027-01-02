/*
 * steady-parameters: a loop's variable that every round leaves as it was is a constant.
 *
 *     b1(j, k, l):  j' = j * (k - j) * (l - k);  k' = l * k - (l - j) * k;  ...
 *                   br b1(j', k', l')        entered with (1, 2, 3), and j' is 1, k' 2, l' 3
 *
 * No one of them shows it alone, so all are assumed to be constants at first (sparse constant
 * propagation, Wegman and Zadeck, without the branches): each value is worked out from its
 * operands until nothing changes, and one that is found to differ takes what reads it with it.
 * The arguments that pass such a constant become it, and the parameters go as trivial ones do.
 * Misc/whetstone's module 6 (integer arithmetic) computes nothing else.
 */
#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "vir/integer-fold.h"
#include "vir/alias.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* the function is gone through this often at most; each time a loop's parameter can change
   what an earlier block reads */
constexpr uint32_t ROUNDS = 8;

enum class Known : uint8_t {
    Nothing, /* no argument or operand has been worked out yet */
    Constant,
    Varies,
};

struct Knowledge {
    int64_t value = 0;
    uint32_t constant =
        0; /* the constant instruction it is from; 0: it was computed */
    Known known = Known::Nothing;
};

struct Steady {
    vir::Function *f = nullptr;
    Knowledge *of = nullptr; /* per value */

    bool starts_with_constant() const;
    Knowledge computed(uint32_t v) const;
    bool passes_arguments(const vir::Insn &br);
    bool settles();
    uint32_t arguments_replace();
};

/* some loop is entered with a constant for a parameter that the loop computes anew */
bool Steady::starts_with_constant() const
{
    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t t = vir::block_terminator(f, b);
        if (!t || f->insns[t].op != vir::Op::Br || f->insns[t].a > b)
            continue;
        const vir::Block &header = f->blocks[f->insns[t].a];
        for (uint32_t i = 0; i < header.parameter_count; i++)
            if (vir::integer_operands(f->insns[f->extra[f->insns[t].c + i]]))
                return true;
    }
    return false;
}

/* what v, which is no parameter, is by what is known of its operands */
Knowledge Steady::computed(uint32_t v) const
{
    const vir::Insn &in = f->insns[v];
    const uint32_t operands = vir::integer_operands(in);
    if (!operands)
        return {.known = Known::Varies};
    const Knowledge a = of[in.a];
    Knowledge b = {.known = Known::Constant};
    if (operands == 2)
        b = of[in.b];
    if (a.known == Known::Varies || b.known == Known::Varies)
        return {.known = Known::Varies};
    if (a.known == Known::Nothing || b.known == Known::Nothing)
        return {};
    Knowledge result = {.known = Known::Constant};
    if (!vir::integer_fold(in, a.value, b.value, &result.value))
        return {.known = Known::Varies};
    return result;
}

/* the parameters that br's arguments go to; whether that says anything new of one */
bool Steady::passes_arguments(const vir::Insn &br)
{
    const vir::Block &to = f->blocks[br.a];
    bool changed = false;

    for (uint32_t i = 0; i < to.parameter_count; i++) {
        Knowledge &parameter = of[to.first + i];
        const Knowledge &argument = of[f->extra[br.c + i]];

        if (argument.known == Known::Nothing ||
            parameter.known == Known::Varies)
            continue;
        if (parameter.known == Known::Nothing) {
            parameter = argument;
            changed = true;
        } else if (argument.known == Known::Varies ||
                   argument.value != parameter.value) {
            parameter = {.known = Known::Varies};
            changed = true;
        } else if (!parameter.constant) {
            parameter.constant = argument.constant;
        }
    }
    return changed;
}

/* everything worked out until nothing changes; false: that takes too long */
bool Steady::settles()
{
    for (uint32_t v = 0; v < f->constant_count; v++) {
        of[v].known = Known::Varies;
        if (vir::alias::signed_constant(f, v, &of[v].value)) {
            of[v].known = Known::Constant;
            of[v].constant = v;
        }
    }
    for (uint32_t round = 0; round < ROUNDS; round++) {
        bool changed = false;
        for (uint32_t b = 0; b < f->block_count; b++) {
            const vir::Block &k = f->blocks[b];
            const uint32_t end = k.first + k.insn_count;
            for (uint32_t v = k.first + k.parameter_count; v < end; v++) {
                const Knowledge now = computed(v);
                changed |= now.known != of[v].known;
                of[v] = now;
                if (f->insns[v].op == vir::Op::Br)
                    changed |= passes_arguments(f->insns[v]);
            }
        }
        if (!changed)
            return true;
    }
    return false;
}

/* the constant itself for each argument that is one to a parameter that always is it */
uint32_t Steady::arguments_replace()
{
    uint32_t replaced = 0;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t t = vir::block_terminator(f, b);
        if (!t || f->insns[t].op != vir::Op::Br)
            continue;
        const vir::Block &to = f->blocks[f->insns[t].a];
        for (uint32_t i = 0; i < to.parameter_count; i++) {
            const Knowledge &parameter = of[to.first + i];
            uint32_t *argument = &f->extra[f->insns[t].c + i];

            if (parameter.known != Known::Constant || !parameter.constant ||
                *argument == parameter.constant ||
                f->insns[parameter.constant].type !=
                    f->insns[to.first + i].type)
                continue;
            *argument = parameter.constant;
            replaced++;
        }
    }
    return replaced;
}

} // namespace

bool steady_parameters_run(vir::Function *f, vir::PassContext *ctx)
{
    Steady steady = {.f = f};

    if (!steady.starts_with_constant())
        return false;
    const common::AutoFree of =
        static_cast<Knowledge *>(calloc(f->insn_count, sizeof(Knowledge)));
    if (!of)
        return false;
    steady.of = of;
    if (!steady.settles())
        return false;
    const uint32_t replaced = steady.arguments_replace();
    if (!replaced)
        return false;
    ctx->changes += replaced;
    vir::parameters_trivial_remove(f, ctx);
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
