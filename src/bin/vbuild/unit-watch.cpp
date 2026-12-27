// The rules by which a unit compiled behind an added -include file is held to
// be the one compiled alone (doc/PLAN-header-sharing.md, HS4, HS5).  The
// compiler tells what happens (frontend/cplusplus/prefix-fact.h); all that is
// kept of it and concluded from it is here:
//
//  - what the unit depends on is in a file it has reached itself by then
//  - a file is reached as a unit alone reaches it
//  - what is emitted in the order of its declaration has the unit's order,
//    not that of the added file
#include "unit-watch.h"

#include <algorithm>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vbuild
{

namespace
{

using cplusplus::PrefixEntity;
using cplusplus::PrefixFact;

constexpr uint32_t no_token = UINT32_MAX;

const char *fact_name(PrefixFact fact)
{
    switch (fact) {
    case PrefixFact::Reached:
        return "reached";
    case PrefixFact::ReachedAfterMacros:
        return "included-after-macros";
    case PrefixFact::ReachedByOtherPath:
        return "included-by-other-path";
    case PrefixFact::ReachedNested:
        return "included-nested";
    case PrefixFact::MacroUsed:
        return "macro";
    }
    return "";
}

class UnitWatch final : public cplusplus::PrefixWatch
{
  public:
    explicit UnitWatch(void (*missed)(const char *, const char *))
        : missed(missed)
    {
    }

    void tell(PrefixFact fact, const char *path, uint32_t position) override
    {
        if (fact == PrefixFact::Reached)
            reached.emplace(path, position);
        else
            missed(fact_name(fact), path);
    }

    void unit_begins(const cplusplus::PrefixText &of, uint64_t count) override
    {
        text = &of;
        leading = count;
    }

    void analyses(uint32_t token) override
    {
        within = token;
    }

    void lowers(uint32_t count, uint32_t *order) override
    {
        lowering = true;
        std::vector<Placed> placed;
        for (uint32_t i = 0; i < count; i++)
            placed.push_back({place(explicit_at[i]), i});
        put_in_order(placed, order);
    }

    void aside(bool begins) override
    {
        if (begins)
            asides++;
        else
            asides--;
    }

    void named_again(uint64_t number, uint32_t token, Again how) override
    {
        again[number].push_back({.token = token, .how = how});
    }

    void revealed(uint64_t number) override
    {
        made_visible.insert(number);
    }

    void made_explicitly() override
    {
        explicit_at.push_back(within);
    }

    // An entity several files declare (a typedef of <stdarg.h> and of
    // glibc's <wchar.h>) the unit has from any of them, and one it declares
    // itself is its own
    void uses(PrefixEntity entity) override
    {
        if (!text || asides || entity.number >= leading ||
            !used.insert(entity.number).second)
            return;
        const char *first = text->file(entity.token);
        bool held = !first || has(first);
        if (auto named = again.find(entity.number); named != again.end()) {
            for (const Named &n : named->second) {
                const char *path = text->file(n.token);
                if (!path || (n.how != Again::Defines && has(path)))
                    held = true;
            }
        }
        if (!held)
            missed("depends-on", first);
    }

    void uses_text(uint32_t token) override
    {
        if (!text || asides)
            return;
        const char *path = text->file(token);
        if (path && !has(path))
            missed("depends-on", path);
    }

    // A class the unit has only a forward declaration of is not complete in
    // it: the file that defines it is the one to have
    void uses_defined(PrefixEntity class_, PrefixEntity from) override
    {
        if (!text || asides || class_.number >= leading ||
            !defined.insert(class_.number).second)
            return;
        uint32_t at = from.token;
        if (auto named = again.find(from.number); named != again.end())
            for (const Named &n : named->second)
                if (n.how == Again::Defines)
                    at = n.token;
        uses_text(at);
    }

    // Not what an instantiation or a candidate asks: a specialization that
    // means different things at different points is ill-formed
    // ([temp.point]/7), and one the unit does not have may ask.  Nor what
    // the lowering asks, of every class there is
    void asks_defined(PrefixEntity class_, PrefixEntity from) override
    {
        if (text && !lowering && !text->tentative())
            uses_defined(class_, from);
    }

    void unit_order(const PrefixEntity *entities, uint32_t count,
                    uint32_t *order) override
    {
        std::vector<Placed> placed;
        for (uint32_t i = 0; i < count; i++)
            placed.push_back({place(entities[i]), i});
        put_in_order(placed, order);
    }

    bool precedes(uint32_t a, uint32_t b) override
    {
        return place(a) < place(b);
    }

  private:
    struct Named {
        uint32_t token;
        Again how;
    };
    // where the unit has something: when it reaches it, then the token
    using Place = std::pair<uint64_t, uint32_t>;
    using Placed = std::pair<Place, uint32_t>;

    bool has(const char *path) const
    {
        auto found = reached.find(path);
        return found != reached.end() && found->second <= within;
    }

    Place place(uint32_t token) const
    {
        if (token == no_token)
            return {UINT64_MAX, token};
        if (text && text->file(token))
            return {text->reached(token), token};
        return {uint64_t{token} << 32 | UINT32_MAX, token};
    }

    // Of its first declaration in the unit; a friend declaration is none
    Place place(PrefixEntity entity) const
    {
        Place first = place(entity.token);
        if (made_visible.contains(entity.number))
            first = place(no_token);
        if (auto named = again.find(entity.number); named != again.end())
            for (const Named &n : named->second)
                if (n.how != Again::Befriends)
                    first = std::min(first, place(n.token));
        return first;
    }

    static void put_in_order(std::vector<Placed> &placed, uint32_t *order)
    {
        std::sort(placed.begin(), placed.end());
        for (const Placed &p : placed)
            *order++ = p.second;
    }

    void (*missed)(const char *why, const char *what);
    const cplusplus::PrefixText *text = nullptr;
    uint64_t leading = 0;
    uint32_t within = no_token;
    uint32_t asides = 0;
    bool lowering = false;
    // the files of the added one the unit has reached (by the compiler's
    // string for each), and the token of the unit each was reached before
    std::unordered_map<const char *, uint32_t> reached;
    std::unordered_map<uint64_t, std::vector<Named>> again;
    std::unordered_set<uint64_t> made_visible;
    std::unordered_set<uint64_t> used;
    std::unordered_set<uint64_t> defined;
    std::vector<uint32_t> explicit_at;
};

} // namespace

cplusplus::PrefixWatch *unit_watch(void (*missed)(const char *why,
                                                  const char *what))
{
    static UnitWatch watch(missed);
    return &watch;
}

} // namespace vbuild
