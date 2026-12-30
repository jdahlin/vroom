/*
 * recursion-groups.cpp: the functions of a unit that call each other in a circle.  None of them is inlined
 * (virbuild_inline_callee), wherever the call is: the copy would bring calls of the next one, those the one behind it,
 * and so on until the caller is full.  Each caller of SQLite's parse tree walkers was 84 KB.
 *
 * Tarjan's algorithm over the calls that name their callee, without recursion.  A function that only calls itself is in
 * no circle: vir/inline.cpp has a rule for it.
 */
module;

#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

namespace
{

class GroupSearch
{
  public:
    GroupSearch(const gen::PrebuiltFunctions &all,
                common::vector<uint8_t> *result)
        : functions(all), circles(*result), span(all.symbol_span())
    {
        numbers.resize(span);
        lows.resize(span);
        closed.resize(span);
    }

    void run()
    {
        for (uint32_t s = 0; s < span; s++)
            if (functions.find(s) && !numbers[s])
                from(s);
    }

  private:
    struct Visit {
        uint32_t symbol, next;
    };

    void reach(uint32_t s)
    {
        numbers[s] = lows[s] = ++count;
        open.push_back(s);
        way.push_back({.symbol = s, .next = functions.find(s)->constant_count});
    }

    /* the next function that the one of `at` calls; `span`: none is left */
    uint32_t next_callee(Visit *at) const
    {
        const vir::Function *f = functions.find(at->symbol);
        while (at->next < f->insn_count) {
            const vir::Insn &in = f->insns[at->next++];
            if (!vir::op_is_call(in.op))
                continue;
            const vir::Insn &to = f->insns[in.a];
            if (to.op == vir::Op::Symaddr && to.a < span &&
                functions.find(to.a))
                return to.a;
        }
        return span;
    }

    /* the group whose first function is s, all of it reached */
    void close(uint32_t s)
    {
        const bool alone = open.back() == s;
        uint32_t member = span;
        while (member != s) {
            member = open.back();
            open.pop_back();
            closed[member] = 1;
            circles[member] = static_cast<uint8_t>(!alone);
        }
    }

    void from(uint32_t root)
    {
        reach(root);
        while (!way.empty()) {
            const uint32_t s = way.back().symbol;
            const uint32_t callee = next_callee(&way.back());
            if (callee != span) {
                if (!numbers[callee])
                    reach(callee);
                else if (!closed[callee])
                    lows[s] = std::min(lows[s], numbers[callee]);
                continue;
            }
            way.pop_back();
            if (!way.empty()) {
                uint32_t &low = lows[way.back().symbol];
                low = std::min(low, lows[s]);
            }
            if (lows[s] == numbers[s])
                close(s);
        }
    }

    const gen::PrebuiltFunctions &functions;
    common::vector<uint8_t> &circles;
    uint32_t span;
    uint32_t count = 0;
    /* by symbol: the order it was reached in, and the lowest of those it leads back to */
    common::Owned<common::vector<uint32_t>> numbers, lows;
    common::Owned<common::vector<uint8_t>> closed;
    common::Owned<common::vector<uint32_t>> open;
    common::Owned<common::vector<Visit>> way;
};

} // namespace

void virbuild_circles_find(const cc::Unit *c, common::vector<uint8_t> *circles)
{
    circles->clear();
    circles->resize(c->prebuilt_functions->symbol_span());
    GroupSearch(*c->prebuilt_functions, circles).run();
}

} // namespace codegen

} // extern "C++"
