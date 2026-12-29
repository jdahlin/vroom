/*
 * recursion.cpp: the lint unconditional_recursion: a function that calls
 * itself whatever way it takes.
 */
module;

#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

class RecursionSearch
{
  public:
    explicit RecursionSearch(const Flow &graph)
        : flow(graph), behind(graph, FlowIndex::By::From)
    {
        states.resize(flow.blocks.size(), State::New);
    }
    /* no way from the first block ends, or goes round, before a call of the
       function itself */
    bool run()
    {
        return !may_return(0) && is_called;
    }

  private:
    enum class State : uint8_t { New, Open, Done };
    bool may_return(uint32_t start);
    bool ends(uint32_t block);

    const Flow &flow;
    FlowIndex behind;
    OwnedArray<State> states;
    /* the blocks on the way, and which of its edges each looks at next */
    struct Open {
        uint32_t block = 0, next = 0;
    };
    bool is_called = false;
};

/* whether nothing behind block is looked at */
bool RecursionSearch::ends(uint32_t block)
{
    if (flow.blocks[block].is_panic)
        return true;
    const FlowCall *found = nullptr;
    for (const FlowCall &call : flow.own_calls)
        if (!found && call.block == block)
            found = &call;
    if (!found)
        return false;
    is_called = is_called || !found->is_tail;
    return true;
}

bool RecursionSearch::may_return(uint32_t start)
{
    OwnedArray<Open> way;
    states[start] = State::Open;
    way.push_back({.block = start, .next = behind.first[start]});
    while (!way.empty()) {
        Open &last = way[way.size() - 1];
        const uint32_t block = last.block;
        const uint32_t end = behind.first[block + 1];
        const bool is_first = last.next == behind.first[block];
        if (is_first && ends(block))
            last.next = end;
        else if (is_first && last.next == end)
            return true;
        if (last.next == end) {
            states[block] = State::Done;
            way.pop_back();
            continue;
        }
        const uint32_t to = behind.blocks[last.next++];
        if (states[to] == State::Open)
            return true;
        if (states[to] == State::New) {
            states[to] = State::Open;
            way.push_back({.block = to, .next = behind.first[to]});
        }
    }
    return false;
}

} // namespace

void check_recursion(Unit &unit, const Flow &flow, const Function &f)
{
    if (!flow.own_calls.empty() && unit.has_levels &&
        RecursionSearch(flow).run())
        unit.lint(Lint::UnconditionalRecursion, f.at,
                  "function cannot return without recursing");
}

} // namespace rust

} // extern "C++"
