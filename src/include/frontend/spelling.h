/* spelling.h: "did you mean": clang's typo correction, of C and C++ */
#ifndef VCC_FRONTEND_SPELLING_H
#define VCC_FRONTEND_SPELLING_H

#include <stdint.h>
#include <string_view>

#include "common/keep-extremum.h"
#include "frontend/edit-distance.h"

namespace frontend
{

/* the name closest to `written` of those offered: at most a third of its
   characters away.  None when two are equally close, or when the distance is
   more than a third of the name (clang's CorrectTypo) */
class SpellingSearch
{
  public:
    SpellingSearch() = default;
    explicit SpellingSearch(std::string_view written)
        : written(written), best((static_cast<int>(written.size()) + 2) / 3)
    {
    }
    /* whether `name` is as close as the best so far, or closer: what a name
       is need be asked of no other */
    bool is_close(std::string_view name)
    {
        return is_close_keyword(name) && !is_reserved(name);
    }
    /* (a keyword may be _Bool) */
    bool is_close_keyword(std::string_view name)
    {
        distance = edit_distance(written, name, best);
        return distance <= best;
    }
    /* `name`, which is_close was just asked of: whether it is the best */
    bool offer(std::string_view name)
    {
        if (distance == best && !found.empty()) {
            tied = tied || name != found;
            return false;
        }
        best = distance;
        found = name;
        tied = false;
        return true;
    }
    /* the correction; empty: none */
    std::string_view correction() const
    {
        /* (`far` is a macro of <windows.h>) */
        bool distant = best > 0 && static_cast<int>(written.size()) / best < 3;
        return tied || distant ? std::string_view() : found;
    }

  private:
    static bool is_reserved(std::string_view name)
    {
        return name.size() > 1 && name[0] == '_' &&
               (name[1] == '_' || (name[1] >= 'A' && name[1] <= 'Z'));
    }

    std::string_view written;
    std::string_view found;
    int best = 0;
    int distance = 0;
    bool tied = false;
};

/* -fspell-checking-limit: how many names of a unit are corrected, those
   without a correction counted (clang: each is looked for everywhere) */
class SpellingLimit
{
  public:
    SpellingLimit() = default;
    /* pp::option_spell_limit */
    explicit SpellingLimit(int option) : option(option)
    {
    }
    bool takes_one()
    {
        if (option == unlimited)
            return true;
        return option != off && used++ < (option ? option : by_default);
    }

  private:
    static constexpr int off = -2, unlimited = -1, by_default = 50;
    int option = 0;
    int used = 0;
};

/* the header of C's or POSIX's library that declares `name`, a function,
   type, macro or object; empty: none known */
std::string_view library_header_of(std::string_view name);

} // namespace frontend
#endif
