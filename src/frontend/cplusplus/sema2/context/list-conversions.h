/*
 * list-conversions.h: what one ranking of a braced-init-list has found of
 * the lists nested in it ([over.ics.list]).  Whether an object of a class
 * can be initialized from a list is found by initializing one, which ranks
 * and then converts each list in it: without these, each level of nesting
 * would multiply the work by the times a level asks.
 */
#pragma once

#include "../model/function.h"

namespace cplusplus::sema2
{

class ListConversions
{
  public:
    struct Found {
        /* none: there is no conversion */
        bool converts = false;
        /* the constructor (none: an aggregate's initialization) */
        Optional<Function> by;
    };
    /* a ranking under way: when the outermost ends, what was found is
       forgotten (a class may be completed before the next) */
    class Ranking
    {
      public:
        explicit Ranking(ListConversions &of) : of(of)
        {
            of.depth++;
        }
        ~Ranking()
        {
            if (--of.depth == 0 && !of.entries.empty())
                of.forget();
        }
        Ranking(const Ranking &) = delete;
        Ranking &operator=(const Ranking &) = delete;

      private:
        ListConversions &of;
    };

    /* what `list` to `to` was found to be, asked in `scope` (whose access
       and complete classes it depends on) */
    Optional<Found> find(ExpressionIndex list, StoredType to,
                         ScopeIndex scope) const
    {
        for (uint32_t at = newest_of(list); at; at = entries[at - 1].before)
            if (entries[at - 1].to == to && entries[at - 1].scope == scope)
                return entries[at - 1].found;
        return none_value;
    }
    /* ... kept, unless the ranking is the outermost: nothing asks again */
    void keep(ExpressionIndex list, StoredType to, ScopeIndex scope,
              Found found)
    {
        if (depth < 2)
            return;
        entries.append({.to = to,
                        .scope = scope,
                        .found = found,
                        .before = newest_of(list)});
        newest.insert_or_assign(list, entries.size());
    }

  private:
    uint32_t newest_of(ExpressionIndex list) const
    {
        auto known = newest.find(list);
        if (known == newest.end())
            return 0;
        return known->second;
    }
    struct Entry {
        StoredType to;
        ScopeIndex scope;
        Found found;
        /* the one before it of the same list, its position plus one */
        uint32_t before = 0;
    };
    void forget()
    {
        entries.clear();
        newest.clear();
    }
    OwnedArray<Entry> entries;
    /* the position plus one of the last entry of each list */
    unordered_map<ExpressionIndex, uint32_t> newest;
    uint32_t depth = 0;
};

} // namespace cplusplus::sema2
