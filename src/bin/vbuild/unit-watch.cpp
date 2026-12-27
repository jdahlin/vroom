// The rules by which a unit compiled behind an added -include file is held to
// be the one compiled alone (doc/PLAN-header-sharing.md, HS4, HS5).  The
// compiler tells what happens (frontend/cplusplus/prefix-fact.h); all that is
// kept of it and concluded from it is here:
//
//  - what the unit depends on is in a file it has reached itself by then
//  - so is what a file it reaches depends on, which may lean on another file
//    of the added one that it does not include
//  - an answer the analysis keeps (an instantiation) is behind what was asked
//    for it, whoever asked first: the questions are kept with it
//  - a file is reached as a unit alone reaches it
//  - what is emitted in the order of its declaration has the unit's order,
//    not that of the added file
#include "unit-watch.h"

#include "common/hash.h"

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

    void unit_begins(const cplusplus::PrefixText &of, uint64_t count,
                     uint32_t first) override
    {
        if (!declared.empty())
            // (the last token of all is the end of the added file)
            declared.back().end = std::max(declared.back().end, first - 2);
        text = &of;
        leading = count;
        unit_first = first;
        within = no_token;
        // (of what a file asks again, the first time is the one to hold)
        std::unordered_map<const char *, Questions> known;
        for (const Declared &d : declared) {
            const char *path = text->file(d.end);
            for (const Question &q : d.asked)
                if (path && !is_beside(q, path) &&
                    known[path].insert(q.key()).second)
                    leaning[path].push_back({d.end, q});
        }
        // (`declared` is left: a child's allocations would go where it was,
        // and copy a page of the server's for each)
        // once, before the unit: the server's children have them all
        for (const auto &[path, asked] : leaning)
            for (const auto &[at, question] : asked) {
                (void)section(at);
                find_sections(question);
            }
        for (const auto &[kept, asked] : answers)
            for (const Question &q : asked)
                find_sections(q);
        first_sections.swap(sections);
    }

    void analyses(uint32_t token) override
    {
        within = token;
        if (text || token == no_token)
            return;
        if (!declared.empty())
            declared.back().end = token - 1;
        declared.push_back({.end = token, .asked = {}, .known = {}});
    }

    void lowers(uint32_t count, uint32_t *order) override
    {
        lowering = true;
        for (const auto &[path, position] : reached)
            if (auto found = leaning.find(path); found != leaning.end())
                for (const auto &[at, question] : found->second)
                    if (Place limit = place(at); limit.first != UINT64_MAX)
                        check(question, limit);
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

    void uses(PrefixEntity entity) override
    {
        ask({.kind = Question::Uses, .of = entity, .from = entity});
    }

    void uses_text(uint32_t token) override
    {
        ask({.kind = Question::Text, .of = {UINT64_MAX, token}, .from = {}});
    }

    void uses_defined(PrefixEntity class_, PrefixEntity from) override
    {
        ask({.kind = Question::Defined, .of = class_, .from = from});
    }

    void asks_defined(PrefixEntity class_, PrefixEntity from) override
    {
        ask({.kind = Question::Defined,
             .of = class_,
             .from = from,
             .is_sweeping = lowering});
    }

    void answer_begins() override
    {
        open.push_back({});
    }

    void answer_ends(uint64_t kept) override
    {
        Asker ended = std::move(open.back());
        open.pop_back();
        if (kept == UINT64_MAX || ended.asked.empty())
            return;
        std::vector<Question> &behind = answers[kept];
        Questions known;
        for (const Question &q : ended.asked)
            if (known.insert(q.key()).second)
                behind.push_back(q);
        // (used before it was made)
        if (auto used = checked.find(kept); used != checked.end())
            for (const Question &q : ended.asked)
                check(q, used->second);
    }

    void uses_answer(uint64_t kept) override
    {
        ask({.kind = Question::Answer,
             .of = {kept, no_token},
             .from = {},
             .is_sweeping = lowering});
    }

    void looks_up(uint32_t lookup) override
    {
        bool is_behind = false;
        for (const Asker &asker : open)
            is_behind = is_behind || !asker.is_candidate;
        if (is_behind)
            ask({.kind = Question::Found,
                 .of = {lookup, no_token},
                 .from = {}});
        else
            found_by_unit.insert(lookup);
    }

    void finds_since(uint32_t lookup) override
    {
        if (found_by_unit.contains(lookup))
            missed("found-since", "");
        found_since.insert(lookup);
    }

    void candidate_begins(PrefixEntity candidate) override
    {
        open.push_back({.candidate = candidate, .is_candidate = true});
    }

    void candidate_ends() override
    {
        open.pop_back();
    }

    void unit_order(const PrefixEntity *entities, uint32_t count,
                    uint32_t *order) override
    {
        std::vector<Placed> placed;
        for (uint32_t i = 0; i < count; i++)
            placed.push_back({place(entities[i]), i});
        put_in_order(placed, order);
    }

    void order_unknown(uint32_t token) override
    {
        if (place(token).first != UINT64_MAX)
            missed("order", text->file(token));
    }

    bool precedes(uint32_t a, uint32_t b) override
    {
        return place(a) < place(b);
    }

    bool is_reached(uint32_t token) override
    {
        return place(token).first != UINT64_MAX;
    }

  private:
    struct Named {
        uint32_t token;
        Again how;
    };
    // where the unit has something: when it reaches it, then the token
    using Place = std::pair<uint64_t, uint32_t>;
    using Placed = std::pair<Place, uint32_t>;

    // What the analysis asked, to be answered as in the unit alone
    struct Question {
        // Found: a lookup finds what it did (`of` has its number)
        enum Kind : uint8_t { Uses, Defined, Text, Answer, Found } kind;
        PrefixEntity of;
        PrefixEntity from; // Defined: what the class is an instantiation of
        // asked for this candidate alone: one the unit does not have asks
        // nothing
        PrefixEntity candidate = {.number = UINT64_MAX, .token = no_token};
        // the lowering asks it of every class there is: it is the unit's only
        // in an answer that the unit uses
        bool is_sweeping = false;

        // which question it is, whole: one taken for another is not checked
        struct Key {
            uint64_t what;
            uint64_t candidate;
            bool operator==(const Key &) const = default;
        };
        struct KeyHash {
            size_t operator()(const Key &key) const
            {
                return common::hash_combine(common::hash_u64(key.what),
                                            key.candidate);
            }
        };
        Key key() const
        {
            uint64_t what = of.number;
            if (kind == Text)
                what = of.token;
            return {what << 3 | kind, candidate.number};
        }
    };
    using Questions = std::unordered_set<Question::Key, Question::KeyHash>;
    // An answer in the making, or a candidate being judged
    struct Asker {
        std::vector<Question> asked = {};
        PrefixEntity candidate = {.number = UINT64_MAX, .token = no_token};
        bool is_candidate = false;
    };
    // A top-level declaration of the added files
    struct Declared {
        uint32_t end; // its last token
        std::vector<Question> asked;
        Questions known;
    };

    void ask(Question q)
    {
        if (asides)
            return;
        // (what the unit itself made has nothing behind it but an answer)
        if (text && q.kind != Question::Text && q.of.number >= leading &&
            (q.kind != Question::Defined || q.from.number >= leading) &&
            !answers.contains(q.of.number))
            return;
        for (size_t i = open.size(); i-- > 0;) {
            Asker &asker = open[i];
            if (asker.is_candidate)
                q.candidate = asker.candidate;
            else
                asker.asked.push_back(q);
        }
        if (q.is_sweeping)
            return;
        if (text) {
            Place now = {UINT64_MAX, no_token};
            if (within != no_token)
                now = {uint64_t{within} << 32 | UINT32_MAX, no_token};
            // (what the unit has by now it has from here on)
            if (settled.insert(q.key()).second)
                check(q, now);
        } else if (within != no_token && !declared.empty() &&
                   declared.back().known.insert(q.key()).second) {
            declared.back().asked.push_back(q);
        }
    }

    // The unit, at `limit`, gives the question the answer it had
    void check(const Question &q, Place limit)
    {
        if (q.candidate.number != UINT64_MAX && !holds(q.candidate, limit))
            return;
        if (q.kind == Question::Found) {
            if (found_since.contains(uint32_t(q.of.number)))
                missed("found-since", "");
            found_by_unit.insert(uint32_t(q.of.number));
            return;
        }
        if (q.kind == Question::Uses && !holds(q.of, limit))
            missed("depends-on", text->file(q.of.token));
        uint32_t written = q.of.token;
        if (q.kind == Question::Defined)
            written = defined_at(q.from);
        if (q.kind == Question::Text || q.kind == Question::Defined)
            if (!is_before(written, limit))
                missed("depends-on", text->file(written));
        if (q.kind == Question::Text)
            return;
        auto [at, first] = checked.try_emplace(q.of.number, limit);
        if (!first) {
            if (at->second <= limit)
                return;
            at->second = limit;
        }
        auto behind = answers.find(q.of.number);
        if (behind == answers.end())
            return;
        // (by index: checking makes no answer, but reads this one's)
        for (size_t i = 0; i < behind->second.size(); i++)
            check(behind->second[i], limit);
    }

    // An entity several files declare (a typedef of <stdarg.h> and of
    // glibc's <wchar.h>) the unit has from any of them, and one it declares
    // itself is its own
    bool holds(PrefixEntity entity, Place limit) const
    {
        if (entity.number >= leading || is_before(entity.token, limit))
            return true;
        if (auto named = again.find(entity.number); named != again.end())
            for (const Named &n : named->second)
                if (section(n.token) == UINT64_MAX ||
                    (n.how != Again::Defines && is_before(n.token, limit)))
                    return true;
        return false;
    }

    void find_sections(const Question &q) const
    {
        (void)section(q.of.token);
        if (q.kind == Question::Defined)
            (void)section(defined_at(q.from));
        (void)section(q.candidate.token);
    }

    bool is_before(uint32_t token, Place limit) const
    {
        if (section(token) == UINT64_MAX)
            return true;
        Place at = place(token);
        return at.first != UINT64_MAX && at < limit;
    }

    // A class the unit has only a forward declaration of is not complete in
    // it: the file that defines it is the one to have
    uint32_t defined_at(PrefixEntity class_) const
    {
        uint32_t at = class_.token;
        if (auto named = again.find(class_.number); named != again.end())
            for (const Named &n : named->second)
                if (n.how == Again::Defines)
                    at = n.token;
        return at;
    }

    // Whether a declaration of the file at `path` that asked has the answer
    // wherever it is: from the same file, with nothing behind it
    bool is_beside(const Question &q, const char *path) const
    {
        if (answers.contains(q.of.number))
            return false;
        uint32_t at = q.of.token;
        if (q.kind == Question::Defined)
            at = defined_at(q.from);
        const char *in = text->file(at);
        return !in || in == path;
    }

    // The token's section, found once
    uint64_t section(uint32_t token) const
    {
        if (!text || token >= unit_first)
            return UINT64_MAX;
        if (auto known = first_sections.find(token);
            known != first_sections.end())
            return known->second;
        auto [known, first] = sections.try_emplace(token, UINT64_MAX);
        if (first)
            known->second = text->section(token);
        return known->second;
    }

    Place place(uint32_t token) const
    {
        if (token == no_token)
            return {UINT64_MAX, token};
        if (uint64_t of = section(token); of != UINT64_MAX)
            return {text->reached(of), token};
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
    uint32_t unit_first = 0; // its first token
    // of the server's questions; and of the unit's, apart, so that a child
    // does not write among the server's
    std::unordered_map<uint32_t, uint64_t> first_sections;
    mutable std::unordered_map<uint32_t, uint64_t> sections;
    uint32_t within = no_token;
    uint32_t asides = 0;
    bool lowering = false;
    // the files of the added one the unit has reached (by the compiler's
    // string for each), and the token of the unit each was reached before
    std::unordered_map<const char *, uint32_t> reached;
    std::unordered_map<uint64_t, std::vector<Named>> again;
    std::unordered_set<uint64_t> made_visible;
    std::vector<Asker> open;
    std::vector<Declared> declared;
    // by the file that leans on others: its questions, each with the token
    // it was asked before
    std::unordered_map<const char *, std::vector<std::pair<uint32_t, Question>>>
        leaning;
    // by what the analysis keeps, what is behind it; and where the unit has
    // used it
    std::unordered_map<uint64_t, std::vector<Question>> answers;
    std::unordered_map<uint64_t, Place> checked;
    Questions settled; // the unit's questions, by key
    // the lookups whose answer the unit has; and those it adds to
    std::unordered_set<uint32_t> found_by_unit, found_since;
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
