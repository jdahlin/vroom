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

#include "common/hash-table.h"

#include <algorithm>
#include <bit>
#include <tuple>
#include <vector>

namespace vbuild
{

namespace
{

using cplusplus::PrefixEntity;
using cplusplus::PrefixFact;

constexpr uint32_t no_token = UINT32_MAX;

// Lists by a key: most keys have none, so what is asked of each is one probe
template <typename Key, typename T> class ListsByKey
{
  public:
    // (moves the lists: one found before is gone)
    std::vector<T> &operator[](Key key)
    {
        auto [at, added] = index.try_emplace(key, uint32_t(lists.size()));
        if (added)
            lists.emplace_back();
        return lists[at->second];
    }
    const std::vector<T> *find(Key key) const
    {
        auto at = index.find(key);
        if (at == index.end())
            return nullptr;
        return &lists[at->second];
    }
    bool contains(Key key) const
    {
        return index.contains(key);
    }

  private:
    common::unordered_map<Key, uint32_t> index;
    std::vector<std::vector<T>> lists;
};

const char *fact_name(PrefixFact fact)
{
    switch (fact) {
    case PrefixFact::Reached:
        return "reached";
    case PrefixFact::ReachedAfterMacros:
        return "included-after-macros";
    case PrefixFact::ReachedByOtherPath:
        return "included-by-other-path";
    case PrefixFact::ReachedWithin:
        return "included-within";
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
            reached.try_emplace(path, position);
        else
            missed(fact_name(fact), path);
    }

    void unit_begins(const cplusplus::PrefixText &of, uint64_t count,
                     uint32_t first) override
    {
        // (asked until now of a unit that has everything)
        lacking.clear();
        if (!declared.empty())
            // (the last token of all is the end of the added file)
            declared.back().end = std::max(declared.back().end, first - 2);
        text = &of;
        leading = count;
        within = no_token;
        // (of what a file asks again, the first time is the one to hold)
        common::unordered_set<AskedBy> known;
        for (const Declared &d : declared) {
            const char *path = text->file(d.end);
            for (const Question &q : d.asked)
                if (path && !is_beside(q, path) &&
                    known.insert({q.key(), path}).second)
                    leaning[path].push_back({d.end, q});
        }
        // (`declared` is left: a child's allocations would go where it was,
        // and copy a page of the server's for each)
        // once, before the unit: the server's children have them all
        // (`first` - 1 is still the added file's end, and will be the unit's)
        const uint32_t count_added = first - 1;
        sections.reserve(count_added);
        for (uint32_t token = 0; token < count_added; token++) {
            const uint64_t of = text->section(token);
            if (stretches.empty() || stretches.back() != of)
                stretches.push_back(of);
            sections.push_back(uint32_t(stretches.size()) - 1);
        }
    }

    void analyses(uint32_t token) override
    {
        within = token;
        if (text || token == no_token)
            return;
        if (!declared.empty())
            declared.back().end = token - 1;
        declared.push_back({.end = token, .asked = {}});
        known_here.clear();
    }

    void lowers(uint32_t count, uint32_t *order) override
    {
        lowering = true;
        // (as the unit reaches the files: an answer is mostly checked first
        // where it is first used, and then not again)
        std::vector<std::pair<Place, const Leaning *>> files;
        for (const auto &file : reached)
            if (const Leaning *found = leaning.find(file.first))
                files.push_back({place(found->front().first), found});
        std::sort(files.begin(), files.end());
        for (const auto &[first, asked] : files)
            for (const auto &[at, question] : *asked)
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
        mark_renamed(number);
    }

    void altered(uint64_t number, uint32_t token) override
    {
        // (what the unit alters is altered in it alone too)
        if (text)
            return;
        if (token == no_token)
            token = within;
        std::vector<uint32_t> &at = alterations[number];
        if (at.empty() || at.back() != token)
            at.push_back(token);
    }

    void revealed(uint64_t number) override
    {
        made_visible.insert(number);
        mark_renamed(number);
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

    void uses_end(uint64_t lookup, uint32_t token, uint32_t from) override
    {
        ask({.kind = Question::End,
             .of = {uint64_t{from} << 32 | lookup, token},
             .from = {}});
    }

    void ends(uint64_t lookup, Entities at, Entities hidden) override
    {
        const Ended now = {{at.begin(), at.end()},
                           {hidden.begin(), hidden.end()}};
        ended[lookup].assign(1, now);
        if (auto asked = asked_end.find(lookup))
            for (const Asked &a : *asked)
                check_end(now, a);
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
        known_behind.clear();
        for (const Question &q : ended.asked)
            if (known_behind.insert(q.key()).second)
                behind.push_back(q);
        // (used before it was made)
        if (auto used = checked.find(kept); used != checked.end()) {
            const Place place_used = used->second.place();
            for (const Question &q : ended.asked)
                check(q, place_used);
        }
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

    uint32_t unit_order(const PrefixEntity *entities, uint32_t count,
                        uint32_t *order) override
    {
        std::vector<Placed> placed;
        placed.reserve(count);
        for (uint32_t i = 0; i < count; i++)
            if (Place at = place(entities[i]);
                at.first != UINT64_MAX || is_named(entities[i]))
                placed.push_back({at, i});
        put_in_order(placed, order);
        return uint32_t(placed.size());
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

    // (a specialization of a template the unit has may be of an argument that
    // it does not have)
    bool is_defined(PrefixEntity class_, PrefixEntity from) override
    {
        return is_reached(defined_at(from)) && !is_lacking(class_.number);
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
    // a Place in a table (whose entries are copied as bytes)
    struct Limit {
        uint64_t when;
        uint32_t token;
        Place place() const
        {
            return {when, token};
        }
    };
    // The declarations a lookup ends at, and those it then does not find
    struct Ended {
        std::vector<PrefixEntity> at;
        std::vector<PrefixEntity> hidden;
    };
    // ... asked of at a place, having found the declaration at `token`
    struct Asked {
        uint32_t token;
        Place limit;
    };

    // What the analysis asked, to be answered as in the unit alone
    struct Question {
        // Found: a lookup finds what it did (`of` has its number)
        // End: something ends a lookup (`of` has its number)
        enum Kind : uint8_t { Uses, Defined, Text, Answer, Found, End } kind;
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
            uint64_t hashed() const
            {
                return common::hash_combine(common::hash_u64(what), candidate);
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
    using Questions = common::unordered_set<Question::Key>;
    // ... of the file at a path
    struct AskedBy {
        Question::Key key;
        const char *path;
        bool operator==(const AskedBy &) const = default;
        uint64_t hashed() const
        {
            return common::hash_combine(common::hash_u64(key.hashed()),
                                        std::bit_cast<uintptr_t>(path));
        }
    };
    // a file's questions, each with the token it was asked before
    using Leaning = std::vector<std::pair<uint32_t, Question>>;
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
    };

    void ask(Question q)
    {
        if (asides)
            return;
        // (what the unit itself made has nothing behind it but an answer)
        if (text && q.kind != Question::Text && q.kind != Question::End &&
            q.of.number >= leading &&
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
                   known_here.insert(q.key()).second) {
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
        if (q.kind == Question::End) {
            const uint32_t from = uint32_t(q.of.number >> 32);
            Asked asked = {.token = q.of.token, .limit = limit};
            if (from != no_token && section(from) != UINT64_MAX)
                asked.limit = std::min(limit, place(from));
            const uint64_t lookup = uint32_t(q.of.number);
            asked_end[lookup].push_back(asked);
            if (auto found = ended.find(lookup))
                check_end(found->back(), asked);
            return;
        }
        if (q.kind == Question::Uses) {
            if (!holds(q.of, limit))
                missed("depends-on", text->file(q.of.token));
        }
        if (q.kind == Question::Uses || q.kind == Question::Defined)
            if (uint32_t by = altered_by(q.of.number, limit); by != no_token)
                missed("altered", text->file(by));
        uint32_t written = q.of.token;
        if (q.kind == Question::Defined)
            written = defined_at(q.from);
        if (q.kind == Question::Text || q.kind == Question::Defined)
            if (!is_before(written, limit))
                missed("depends-on", text->file(written));
        if (q.kind == Question::Text)
            return;
        auto [at, first] = checked.try_emplace(
            q.of.number, {.when = limit.first, .token = limit.second});
        if (!first) {
            if (at->second.place() <= limit)
                return;
            at->second = {.when = limit.first, .token = limit.second};
        }
        auto behind = answers.find(q.of.number);
        if (!behind)
            return;
        // (checking makes no answer)
        for (const Question &asked : *behind)
            check(asked, limit);
    }

    // Something behind the answer is not the unit's: check, that only looks
    bool is_lacking(uint64_t number)
    {
        auto [known, first] = lacking.try_emplace(number, false);
        if (!first)
            return known->second;
        auto behind = answers.find(number);
        if (!behind)
            return false;
        const Place end = {UINT64_MAX, no_token};
        for (const Question &q : *behind) {
            if (q.candidate.number != UINT64_MAX && !holds(q.candidate, end))
                continue;
            bool lacks = false;
            if (q.kind == Question::Uses)
                lacks = !holds(q.of, end);
            else if (q.kind == Question::Defined)
                lacks = !is_before(defined_at(q.from), end);
            else if (q.kind == Question::Text)
                lacks = !is_before(q.of.token, end);
            if (!lacks &&
                (q.kind == Question::Uses || q.kind == Question::Defined ||
                 q.kind == Question::Answer))
                lacks = is_lacking(q.of.number);
            if (lacks) {
                lacking.insert_or_assign(number, true);
                return true;
            }
        }
        return false;
    }

    // An entity several files declare (a typedef of <stdarg.h> and of
    // glibc's <wchar.h>) the unit has from any of them, and one it declares
    // itself is its own
    bool holds(PrefixEntity entity, Place limit) const
    {
        if (entity.number >= leading || is_before(entity.token, limit))
            return true;
        if (auto named = again.find(entity.number))
            for (const Named &n : *named)
                if (section(n.token) == UINT64_MAX ||
                    (n.how != Again::Defines && is_before(n.token, limit)))
                    return true;
        return false;
    }

    // The lookup ends in the unit too, or would find nothing more
    void check_end(const Ended &found, const Asked &asked) const
    {
        if (!holds_any(found.at, asked.limit) &&
            holds_any(found.hidden, asked.limit))
            missed("depends-on", text->file(asked.token));
    }

    bool holds_any(const std::vector<PrefixEntity> &of, Place limit) const
    {
        for (const PrefixEntity &entity : of)
            if (holds(entity, limit))
                return true;
        return false;
    }

    // The token of a declaration that altered the entity for whoever asked at
    // `limit`, and does not in the unit: it has no such declaration, or has
    // it after what asked, which came after it here
    uint32_t altered_by(uint64_t number, Place limit) const
    {
        auto found = alterations.find(number);
        if (!found)
            return no_token;
        for (uint32_t token : *found)
            if (!is_before(token, limit) &&
                (place(token).first == UINT64_MAX || token < limit.second))
                return token;
        return no_token;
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
        if (auto named = again.find(class_.number))
            for (const Named &n : *named)
                if (n.how == Again::Defines)
                    at = n.token;
        return at;
    }

    // Whether a declaration of the file at `path` that asked has the answer
    // wherever it is: from the same file, with nothing behind it
    bool is_beside(const Question &q, const char *path) const
    {
        if (answers.contains(q.of.number) || alterations.contains(q.of.number))
            return false;
        uint32_t at = q.of.token;
        if (q.kind == Question::Defined)
            at = defined_at(q.from);
        const char *in = text->file(at);
        return !in || in == path;
    }

    // The unit's own tokens are in none
    uint64_t section(uint32_t token) const
    {
        if (token >= sections.size())
            return UINT64_MAX;
        return stretches[sections[token]];
    }

    Place place(uint32_t token) const
    {
        if (token == no_token)
            return {UINT64_MAX, token};
        if (uint64_t of = section(token); of != UINT64_MAX)
            return {text->reached(of), token};
        return {uint64_t{token} << 32 | UINT32_MAX, token};
    }

    // Named again or revealed: most entities are neither
    bool is_renamed(uint64_t number) const
    {
        return number < renamed.size() && renamed[number];
    }

    void mark_renamed(uint64_t number)
    {
        if (number >= renamed.size())
            renamed.resize(number + number / 2 + 1);
        renamed[number] = true;
    }

    // The unit names it, if by a friend declaration alone, or it is named
    // nowhere
    bool is_named(PrefixEntity entity) const
    {
        if (entity.token == no_token || place(entity.token).first != UINT64_MAX)
            return true;
        if (is_renamed(entity.number))
            if (auto named = again.find(entity.number))
                for (const Named &n : *named)
                    if (place(n.token).first != UINT64_MAX)
                        return true;
        return false;
    }

    // Of its first declaration in the unit; a friend declaration is none
    Place place(PrefixEntity entity) const
    {
        Place first = place(entity.token);
        if (!is_renamed(entity.number))
            return first;
        if (made_visible.contains(entity.number))
            first = place(no_token);
        if (auto named = again.find(entity.number))
            for (const Named &n : *named)
                if (n.how != Again::Befriends)
                    first = std::min(first, place(n.token));
        return first;
    }

    static void put_in_order(std::vector<Placed> &placed, uint32_t *order)
    {
        if (!std::is_sorted(placed.begin(), placed.end()))
            std::sort(placed.begin(), placed.end());
        for (const Placed &p : placed)
            *order++ = p.second;
    }

    void (*missed)(const char *why, const char *what);
    const cplusplus::PrefixText *text = nullptr;
    uint64_t leading = 0;
    // the PrefixText::section of each token before the unit's: which of the
    // stretches of one section it is in
    std::vector<uint32_t> sections;
    std::vector<uint64_t> stretches;
    uint32_t within = no_token;
    uint32_t asides = 0;
    bool lowering = false;
    // the files of the added one the unit has reached (by the compiler's
    // string for each), and the token of the unit each was reached before
    common::unordered_map<const char *, uint32_t> reached;
    ListsByKey<uint64_t, Named> again;
    ListsByKey<uint64_t, uint32_t> alterations;
    // the lookups that would go on to find something else, each with what
    // ends it; and where each was asked of, first, with the token it found
    ListsByKey<uint64_t, Ended> ended; // (the last is the one)
    ListsByKey<uint64_t, Asked> asked_end;
    common::unordered_set<uint64_t> made_visible;
    std::vector<bool> renamed; // by number: in one of the two
    std::vector<Asker> open;
    std::vector<Declared> declared;
    // of the last declared; and of an answer that ends
    Questions known_here, known_behind;
    // by the file that leans on others
    ListsByKey<const char *, Leaning::value_type> leaning;
    // by what the analysis keeps, what is behind it; and where the unit has
    // used it
    ListsByKey<uint64_t, Question> answers;
    common::unordered_map<uint64_t, Limit> checked;
    common::unordered_map<uint64_t, bool> lacking; // is_lacking's answers
    Questions settled; // the unit's questions, by key
    // the lookups whose answer the unit has; and those it adds to
    common::unordered_set<uint32_t> found_by_unit, found_since;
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
