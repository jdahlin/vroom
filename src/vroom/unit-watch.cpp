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
//  - what a file searched for, and there was not more of, there is not more of
//    in the unit either
//  - a file is reached as a unit alone reaches it
//  - what is emitted in the order of its declaration has the unit's order,
//    not that of the added file
#include "vroom/unit-watch.h"

#include "common/allocator.h"
#include "common/hash-table.h"
#include "common/owned-array.h"
#include "common/vector.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace vroom
{

namespace
{

using cplusplus::PrefixEntity;
using cplusplus::PrefixFact;
using cplusplus::PrefixSearched;

constexpr uint32_t no_token = UINT32_MAX;

// Lists by a key: most keys have none, so what is asked of each is one probe
template <typename Key, typename T> class ListsByKey
{
  public:
    // (moves the lists: one found before is gone)
    common::vector<T> &operator[](Key key)
    {
        auto [at, added] = index.try_emplace(key, uint32_t(lists.size()));
        if (added)
            lists.push_back({});
        return lists[at->second];
    }
    const common::vector<T> *find(Key key) const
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
    common::vector<common::vector<T>> lists;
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
    UnitWatch(void (*missed)(const char *, const char *),
              std::string_view any_order)
        : missed(missed), any_order(any_order)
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
                    known.insert({.key = q.key(), .path = path}).second)
                    leaning[path].push_back({.before = d.end, .question = q});
        }
        // (`declared` is left: a child's allocations would go where it was,
        // and copy a page of the server's for each)
        // once, before the unit: the server's children have them all
        // (`first` - 1 is still the added file's end, and will be the unit's)
        const uint32_t count_added = first - 1;
        sections.reserve(count_added);
        for (uint32_t token = 0; token < count_added; token++) {
            const uint64_t section = text->section(token);
            if (stretches.empty() || stretches.back() != section)
                stretches.push_back(section);
            sections.push_back((stretches.size()) - 1);
        }
        find_late_gains();
    }

    void analyses(uint32_t token) override
    {
        within = token;
        here = token;
        if (text || token == no_token)
            return;
        if (!declared.empty())
            declared.back().end = token - 1;
        declared.push_back({.end = token, .asked = {}});
        known_here.clear();
    }

    void reads(uint32_t token) override
    {
        here = token;
    }

    uint32_t analyses_body(uint32_t token) override
    {
        return std::exchange(body_at, token);
    }

    void lowers(uint32_t count, uint32_t *order) override
    {
        lowering = true;
        // (as the unit reaches the files: an answer is mostly checked first
        // where it is first used, and then not again)
        common::Owned<common::vector<Leant>> files;
        for (const auto &file : reached)
            if (const Leaning *found = leaning.find(file.first))
                files.push_back(
                    {.first = place(found->front().before), .asked = found});
        std::sort(
            files.begin(), files.end(),
            [](const Leant &a, const Leant &b) { return a.first < b.first; });
        for (const Leant &file : files)
            for (const auto &[at, question] : *file.asked)
                if (Place limit = place(at); limit.first != UINT64_MAX)
                    check(question, limit);
        check_searches();
        common::Owned<common::vector<Placed>> placed;
        for (uint32_t i = 0; i < count; i++)
            placed.push_back({.first = place(explicit_at[i]), .second = i});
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
        if (text) {
            // (what the unit alters is altered in it alone too, but then a
            // file it reaches later has it so)
            if (number < leading && token == no_token)
                altered_in_unit = std::min(altered_in_unit, within);
            return;
        }
        if (token == no_token)
            token = within;
        common::vector<uint32_t> &at = alterations[number];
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

    void made_late(uint64_t number) override
    {
        if (text && number < leading)
            missed("altered", "");
    }

    void lacks(PrefixSearched searched, uint32_t from) override
    {
        // (also aside: that is for what is told elsewhere when it is found)
        const uint64_t key = searched.key();
        if (text) {
            // a shared template searches as at its definition
            if (from != no_token && section(from) != UINT64_MAX)
                if (const auto *now = gained.find(key))
                    for (const PrefixEntity &one : *now)
                        check_gain(
                            one,
                            {.key = key, .token = from, .with = searched.with},
                            place(from));
            return;
        }
        if (from == no_token) {
            from = here;
            for (Asker &asker : open)
                if (!asker.is_candidate)
                    asker.lacked.push_back(
                        {.key = key, .token = from, .with = searched.with});
        }
        if (from != no_token &&
            searches_known
                .insert({.key = key, .token = from, .with = searched.with})
                .second)
            searches[key].push_back(
                {.key = key, .token = from, .with = searched.with});
    }

    void gains(PrefixSearched searched, PrefixEntity one) override
    {
        if (one.token == no_token)
            return;
        gained[searched.key()].push_back(one);
        if (text)
            unit_gains.push_back({.key = searched.key(), .one = one});
    }

    void uses(PrefixEntity entity) override
    {
        ask({.kind = Question::Kind::Uses, .of = entity, .from = entity});
    }

    void uses_text(uint32_t token) override
    {
        ask({.kind = Question::Kind::Text,
             .of = {.number = UINT64_MAX, .token = token},
             .from = {}});
    }

    void uses_end(uint64_t lookup, uint32_t token, uint32_t from) override
    {
        ask({.kind = Question::Kind::End,
             .of = {.number = uint64_t{from} << 32 | lookup, .token = token},
             .from = {}});
    }

    void ends(uint64_t lookup, Entities at, Entities hidden) override
    {
        Ended now = {};
        now.at.append_range(at);
        now.hidden.append_range(hidden);
        ended[lookup].assign(1, now);
        if (const auto *asked = asked_end.find(lookup))
            for (const Asked &a : *asked)
                check_end(now, a);
    }

    void uses_defined(PrefixEntity class_, PrefixEntity from) override
    {
        ask({.kind = Question::Kind::Defined, .of = class_, .from = from});
    }

    void asks_defined(PrefixEntity class_, PrefixEntity from) override
    {
        ask({.kind = Question::Kind::Defined,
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
        Asker asker = open.back();
        open.pop_back();
        if (kept == UINT64_MAX)
            return;
        if (!asker.lacked.empty()) {
            std::sort(asker.lacked.begin(), asker.lacked.end(),
                      [](const Search &a, const Search &b) { return a < b; });
            common::vector<Search> &all = lacked[kept];
            for (const Search &search : asker.lacked)
                if (all.empty() || all.back() != search)
                    all.push_back(search);
        }
        if (asker.asked.empty())
            return;
        common::vector<Question> &behind = answers[kept];
        known_behind.clear();
        for (Question &q : asker.asked)
            if (known_behind.insert(q.key()).second) {
                q.made = within;
                behind.push_back(q);
            }
    }

    void uses_answer(uint64_t kept) override
    {
        ask({.kind = Question::Kind::Answer,
             .of = {.number = kept, .token = no_token},
             .from = {},
             .is_sweeping = lowering});
    }

    void looks_up(uint32_t lookup) override
    {
        bool is_behind = false;
        for (const Asker &asker : open)
            is_behind = is_behind || !asker.is_candidate;
        if (is_behind)
            ask({.kind = Question::Kind::Found,
                 .of = {.number = lookup, .token = no_token},
                 .from = {}});
        else
            found_by_unit.insert(lookup);
    }

    void finds_since(uint32_t lookup, PrefixEntity one) override
    {
        // (at the unit's end: it does not have that file)
        if (!holds(one, {.first = UINT64_MAX, .second = no_token}))
            return;
        if (found_by_unit.contains(lookup))
            missed_since(one.token);
        found_since.try_emplace(lookup, one.token);
    }

    // The unit adds what is declared at the token to an answer it has
    void missed_since(uint32_t token) const
    {
        const char *path = text->file(token);
        if (!path)
            path = ""; // its own text
        missed("found-since", path);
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
        common::Owned<common::vector<Placed>> placed;
        placed.reserve(count);
        // The unit's own have the order they were made in, which is not always
        // that of their places: a variable that a function's body declares has
        // the place of its definition, behind what comes between
        Place next = {.first = UINT64_MAX, .second = no_token};
        for (uint32_t i = count; i-- > 0;) {
            Place at = place(entities[i]);
            if (at.first == UINT64_MAX && !is_named(entities[i]))
                continue;
            if (entities[i].token != no_token &&
                section(entities[i].token) == UINT64_MAX)
                next = at = std::min(at, next);
            placed.push_back({.first = at, .second = i});
        }
        put_in_order(placed, order);
        return (placed.size());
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
    struct Place {
        uint64_t first;
        uint32_t second;
        auto operator<=>(const Place &) const = default;
    };
    struct Placed {
        Place first;
        uint32_t second;
        auto operator<=>(const Placed &) const = default;
    };
    // a Place in a table (whose entries are copied as bytes)
    struct Limit {
        uint64_t when;
        uint32_t token;
        Place place() const
        {
            return {.first = when, .second = token};
        }
    };
    // The declarations a lookup ends at, and those it then does not find
    struct Ended {
        common::vector<PrefixEntity> at;
        common::vector<PrefixEntity> hidden;
    };
    // ... asked of at a place, having found the declaration at `token`
    struct Asked {
        uint32_t token;
        Place limit;
        bool in_body;
    };

    // What the analysis asked, to be answered as in the unit alone
    struct Question {
        // Found: a lookup finds what it did (`of` has its number)
        // End: something ends a lookup (`of` has its number)
        enum class Kind : uint8_t {
            Uses,
            Defined,
            Text,
            Answer,
            Found,
            End
        } kind;
        PrefixEntity of;
        PrefixEntity from; // Defined: what the class is an instantiation of
        // asked for this candidate alone: one the unit does not have asks
        // nothing
        PrefixEntity candidate = {.number = UINT64_MAX, .token = no_token};
        // the lowering asks it of every class there is: it is the unit's only
        // in an answer that the unit uses
        bool is_sweeping = false;
        // asked in the body of a template of the unit's (analyses_body)
        bool in_body = false;
        // behind an answer: the declaration the answer was made in
        uint32_t made = 0;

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
            if (kind == Kind::Text)
                what = of.token;
            return {.what = what << 3 | static_cast<uint8_t>(kind),
                    .candidate = candidate.number};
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
    struct LeanedOn {
        uint32_t before;
        Question question;
    };
    using Leaning = common::vector<LeanedOn>;
    // ... and where the unit reaches the file
    struct Leant {
        Place first;
        const Leaning *asked;
    };
    // What was searched for, and the token it was before
    struct Search {
        uint64_t key;
        uint32_t token;
        uint32_t with;
        auto operator<=>(const Search &) const = default;
        uint64_t hashed() const
        {
            return common::hash_combine(common::hash_u64(key),
                                        uint64_t{with} << 32 | token);
        }
    };
    // what there is of it, which came after the search
    struct Gain {
        PrefixEntity one;
        Search search;
    };
    struct UnitGain {
        uint64_t key;
        PrefixEntity one;
    };
    // An answer in the making, or a candidate being judged
    struct Asker {
        common::vector<Question> asked;
        common::vector<Search> lacked;
        PrefixEntity candidate = {.number = UINT64_MAX, .token = no_token};
        bool is_candidate = false;
    };
    // A top-level declaration of the added files
    struct Declared {
        uint32_t end; // its last token
        common::vector<Question> asked;
    };

    // Of a candidate and one it is judged for, which both have to be the
    // unit's for the question to be: one the unit lacks, or may lack
    PrefixEntity less_sure(PrefixEntity inner, PrefixEntity outer) const
    {
        if (inner.number == UINT64_MAX)
            return outer;
        if (text)
            return holds(inner, {.first = UINT64_MAX, .second = no_token})
                       ? outer
                       : inner;
        return inner.token > outer.token ? inner : outer;
    }

    void ask(Question q)
    {
        if (asides)
            return;
        // (what the unit itself made has nothing behind it but an answer)
        if (text && q.kind != Question::Kind::Text &&
            q.kind != Question::Kind::End && q.of.number >= leading &&
            (q.kind != Question::Kind::Defined || q.from.number >= leading) &&
            !answers.contains(q.of.number))
            return;
        for (size_t i = open.size(); i-- > 0;) {
            Asker &asker = open[i];
            if (asker.is_candidate)
                q.candidate = less_sure(q.candidate, asker.candidate);
            else
                asker.asked.push_back(q);
        }
        if (q.is_sweeping)
            return;
        if (text) {
            Place now = {.first = UINT64_MAX, .second = no_token};
            if (within != no_token)
                now = {.first = uint64_t{within} << 32 | UINT32_MAX,
                       .second = no_token};
            // (before what it may have been asked at already)
            if (body_at != no_token && section(body_at) == UINT64_MAX) {
                now.first = uint64_t{body_at} << 32 | UINT32_MAX;
                q.in_body = true;
                check(q, now);
                return;
            }
            // (what the unit has by now it has from here on)
            if (settled.insert(q.key()).second)
                check(q, now);
        } else if (within != no_token && !declared.empty() &&
                   known_here.insert(q.key()).second) {
            declared.back().asked.push_back(q);
        }
    }

    // The unit has `one`, which came after the search, by `limit`
    void check_gain(PrefixEntity one, const Search &search, Place limit) const
    {
        const uint32_t token = search.token;
        if (one.token <= token || is_beside(one.token, token))
            return;
        if (const char *in = text->file(token);
            in && !any_order.empty() &&
            std::string_view(in).starts_with(any_order))
            return;
        bool has = is_before(one.token, limit);
        if (section(one.token) == UINT64_MAX)
            has = place(one.token) < limit;
        else if (one.number != UINT64_MAX)
            has = holds(one, limit);
        if (has && text->may_count(search.with, one))
            missed("searched-before", text->file(token));
    }

    // Both are in one stretch: the unit has them in the order they came
    bool is_beside(uint32_t a, uint32_t b) const
    {
        return section(a) != UINT64_MAX && section(a) == section(b);
    }

    // Of the added files' own: a search in one file, and what a later one
    // gave it, are the unit's in the other order if it reaches that first
    void find_late_gains()
    {
        for (const Search &search : searches_known)
            if (const auto *of = gained.find(search.key))
                for (const PrefixEntity &one : *of)
                    if (one.token > search.token &&
                        !is_beside(one.token, search.token) &&
                        text->may_count(search.with, one))
                        late_gains.push_back({.one = one, .search = search});
    }

    void check_searches() const
    {
        for (const auto &[one, search] : late_gains)
            if (Place limit = place(search.token); limit.first != UINT64_MAX)
                check_gain(one, search, limit);
        for (const auto &[key, one] : unit_gains)
            if (const auto *of = searches.find(key))
                for (const Search &search : *of)
                    if (Place limit = place(search.token);
                        limit.first != UINT64_MAX)
                        check_gain(one, search, limit);
        if (altered_in_unit != no_token)
            for (const auto &file : reached)
                if (file.second > altered_in_unit)
                    missed("altered", file.first);
    }

    // The unit, at `limit`, gives the question the answer it had
    void check(const Question &q, Place limit)
    {
        if (q.candidate.number != UINT64_MAX && !holds(q.candidate, limit))
            return;
        if (q.kind == Question::Kind::Found) {
            if (auto since =
                    found_since.find(static_cast<uint32_t>(q.of.number));
                since != found_since.end())
                missed_since(since->second);
            found_by_unit.insert(static_cast<uint32_t>(q.of.number));
            return;
        }
        if (q.kind == Question::Kind::End) {
            const auto from = static_cast<uint32_t>(q.of.number >> 32);
            Asked asked = {
                .token = q.of.token, .limit = limit, .in_body = q.in_body};
            if (from != no_token && section(from) != UINT64_MAX)
                asked.limit = std::min(limit, place(from));
            const uint64_t lookup = static_cast<uint32_t>(q.of.number);
            asked_end[lookup].push_back(asked);
            if (const auto *found = ended.find(lookup))
                check_end(found->back(), asked);
            return;
        }
        if (q.kind == Question::Kind::Uses) {
            if (!holds(q.of, limit))
                missed("depends-on", text->file(q.of.token));
        }
        if (q.kind == Question::Kind::Uses || q.kind == Question::Kind::Defined)
            if (uint32_t by = altered_by(q.of.number, limit); by != no_token)
                missed("altered", text->file(by));
        uint32_t written = q.of.token;
        if (q.kind == Question::Kind::Defined)
            written = defined_at(q.from);
        if (q.kind == Question::Kind::Text || q.kind == Question::Kind::Defined)
            if (!is_before(written, limit))
                missed("depends-on", text->file(written));
        if (q.kind == Question::Kind::Text)
            return;
        auto [at, first] = checked.try_emplace(
            q.of.number, {.when = limit.first, .token = limit.second});
        if (!first) {
            if (at->second.place() <= limit)
                return;
            at->second = {.when = limit.first, .token = limit.second};
        }
        // (what made the answer here makes it in the unit too, if the unit
        // has it: the search is no later than that)
        if (const auto *of = lacked.find(q.of.number))
            for (const Search &search : *of)
                if (const auto *now = gained.find(search.key))
                    for (const PrefixEntity &one : *now)
                        check_gain(one, search,
                                   std::min(limit, place(search.token)));
        const auto *behind = answers.find(q.of.number);
        if (!behind)
            return;
        // What was done with the answer before it was made (a function called
        // before its body was needed) did not need it: the unit makes it
        // where it was made here.  (checking makes no answer)
        for (const Question &asked : *behind)
            if (limit.second < asked.made)
                check(asked, std::max(limit, place(asked.made)));
            else
                check(asked, limit);
    }

    // Something behind the answer is not the unit's: check, that only looks
    bool is_lacking(uint64_t number)
    {
        auto [known, first] = lacking.try_emplace(number, false);
        if (!first)
            return known->second;
        const auto *behind = answers.find(number);
        if (!behind)
            return false;
        const Place end = {.first = UINT64_MAX, .second = no_token};
        for (const Question &q : *behind) {
            if (q.candidate.number != UINT64_MAX && !holds(q.candidate, end))
                continue;
            bool lacks = false;
            if (q.kind == Question::Kind::Uses)
                lacks = !holds(q.of, end);
            else if (q.kind == Question::Kind::Defined)
                lacks = !is_before(defined_at(q.from), end);
            else if (q.kind == Question::Kind::Text)
                lacks = !is_before(q.of.token, end);
            if (!lacks && (q.kind == Question::Kind::Uses ||
                           q.kind == Question::Kind::Defined ||
                           q.kind == Question::Kind::Answer))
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
        if (const auto *named = again.find(entity.number))
            for (const Named &n : *named)
                if (section(n.token) == UINT64_MAX ||
                    (n.how != Again::Defines && is_before(n.token, limit)))
                    return true;
        return false;
    }

    // The lookup ends in the unit too, or would find nothing more
    void check_end(const Ended &found, const Asked &asked) const
    {
        if (holds_any(found.at, asked.limit))
            return;
        // (a body's use of what comes behind it: the lookup is over there,
        // and the call is when the template is instantiated)
        const Place end = {.first = UINT64_MAX, .second = no_token};
        if (holds_any(found.hidden, asked.limit) ||
            (asked.in_body && holds_any(found.at, end)))
            missed("depends-on", text->file(asked.token));
    }

    bool holds_any(const common::vector<PrefixEntity> &of, Place limit) const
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
        const auto *found = alterations.find(number);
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
        if (const auto *named = again.find(class_.number))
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
        if (q.kind == Question::Kind::Defined)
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
            return {.first = UINT64_MAX, .second = token};
        if (uint64_t of = section(token); of != UINT64_MAX)
            return {.first = text->reached(of), .second = token};
        return {.first = uint64_t{token} << 32 | UINT32_MAX, .second = token};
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
            if (const auto *named = again.find(entity.number))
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
        if (const auto *named = again.find(entity.number))
            for (const Named &n : *named)
                if (n.how != Again::Befriends)
                    first = std::min(first, place(n.token));
        return first;
    }

    static void put_in_order(common::vector<Placed> &placed, uint32_t *order)
    {
        if (!std::is_sorted(placed.begin(), placed.end()))
            std::sort(placed.begin(), placed.end(),
                      [](const Placed &a, const Placed &b) { return a < b; });
        for (const Placed &p : placed)
            *order++ = p.second;
    }

    void (*missed)(const char *why, const char *what);
    std::string_view any_order;
    const cplusplus::PrefixText *text = nullptr;
    uint64_t leading = 0;
    // the PrefixText::section of each token before the unit's: which of the
    // stretches of one section it is in
    common::vector<uint32_t> sections;
    common::vector<uint64_t> stretches;
    uint32_t within = no_token;
    uint32_t here = no_token; // ... or of a declaration in it
    uint32_t body_at = no_token;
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
    common::vector<bool> renamed; // by number: in one of the two
    common::vector<Asker> open;
    common::vector<Declared> declared;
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
    // the searches, each with the tokens they were made before; those behind
    // an answer; and what there is of each, by PrefixSearched::key
    common::unordered_set<Search> searches_known;
    ListsByKey<uint64_t, Search> searches;
    ListsByKey<uint64_t, Search> lacked;
    ListsByKey<uint64_t, PrefixEntity> gained;
    common::vector<Gain> late_gains;
    common::vector<UnitGain> unit_gains;
    uint32_t altered_in_unit = no_token; // where it first does
    // the lookups whose answer the unit has; and what it adds to others'
    common::unordered_set<uint32_t> found_by_unit;
    common::unordered_map<uint32_t, uint32_t> found_since;
    common::vector<uint32_t> explicit_at;
};

} // namespace

cplusplus::PrefixWatch *unit_watch(void (*missed)(const char *why,
                                                  const char *what),
                                   std::string_view any_order)
{
    void *memory = common::HeapAllocator::allocate(sizeof(UnitWatch));
    return new (common::OwnedPlacement{}, memory) UnitWatch(missed, any_order);
}

} // namespace vroom
