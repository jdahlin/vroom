/*
 * loans.cpp: a place is not used in a way that a reference to it, which is
 * still used later, does not allow (reference.lifetime-elision and Rust's
 * RFC 2094).
 *
 * A loan is there as long as a region that it has to outlive is one of a value
 * that is used later.  Which regions it has to outlive does not depend on where
 * it is asked: the constraints are followed from the loan's own.  So a loan has
 * its carriers, the variables and temporaries with one of those regions, and is
 * live where one of them is.  One that has to outlive a lifetime of the
 * signature is live to the end of the body.
 *
 * Two walks over the blocks: backward for the variables that are used later, and
 * forward for the loans that are made and still live.  A variable that is only
 * dropped later counts if it may have a value, and for the regions its
 * destructor may look at (RegionTable::dropped).
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

using Event = FlowEvent::Kind;
using Step = FlowPlace::Step;

/* so many sets of so many bits */
class BitTable
{
  public:
    void size(uint32_t sets, uint32_t count)
    {
        width = (count + bits - 1) / bits;
        words.resize(size_t{sets} * width);
        for (uint64_t &word : words)
            word = 0;
    }
    uint64_t *of(uint32_t set)
    {
        return words.data() + size_t{set} * width;
    }
    static bool has(const uint64_t *set, uint32_t i)
    {
        return ((set[i / bits] >> (i % bits)) & 1) != 0;
    }
    static void add(uint64_t *set, uint32_t i)
    {
        set[i / bits] |= uint64_t{1} << (i % bits);
    }
    static void remove(uint64_t *set, uint32_t i)
    {
        set[i / bits] &= ~(uint64_t{1} << (i % bits));
    }
    /* to |= from; whether that changes it */
    bool join(uint64_t *to, const uint64_t *from) const
    {
        bool changes = false;
        for (uint32_t i = 0; i < width; i++) {
            changes = changes || (from[i] & ~to[i]);
            to[i] |= from[i];
        }
        return changes;
    }
    void copy(uint64_t *to, const uint64_t *from) const
    {
        for (uint32_t i = 0; i < width; i++)
            to[i] = from[i];
    }
    uint32_t width = 0;

  private:
    static constexpr uint32_t bits = 64;
    OwnedArray<uint64_t> words;
};

/* how much of a place is used */
enum class Reach : uint8_t {
    Shallow, /* it, not what it leads to */
    Deep,
    Drop /* what its destructor sees */
};

class LoanCheck
{
  public:
    LoanCheck(Program &of, const Flow &graph, RegionTable &all,
              const Type *body)
        : program(of), unit(of.unit), flow(graph), table(all), closure(body),
          behind(graph, FlowIndex::By::From)
    {
    }
    void run();

  private:
    void find_carriers();
    void solve_uses();
    void solve_values();
    void solve_loans();
    /* the sets before the event, from those after it */
    void before(const FlowEvent &e, uint64_t *used, uint64_t *dropped) const;
    void value_after(const FlowEvent &e, uint64_t *values) const;
    bool is_live(uint32_t loan, const uint64_t *used, const uint64_t *dropped,
                 const uint64_t *values);
    void walk(uint32_t block, bool reports);

    uint32_t root_of(uint32_t place) const
    {
        while (flow.places[place].parent)
            place = flow.places[place].parent;
        return place;
    }
    bool conflicts(uint32_t lent, uint32_t used, Reach reach) const;
    void check(uint32_t at, const uint64_t *there);
    bool is_moving() const;
    bool is_own(uint32_t place) const;
    void check_stop(uint32_t block, uint32_t at, const uint64_t *there);
    void report(uint32_t at, uint32_t loan);
    bool is_behind(uint32_t place) const
    {
        while (place && flow.places[place].step != Step::Dereference)
            place = flow.places[place].parent;
        return place != 0;
    }
    void report_dead(uint32_t at, uint32_t loan);
    /* what comes next is that a closure becomes a variable */
    bool is_closure_given(uint32_t at) const;
    /* the constraint by which what is lent leaves the body */
    const RegionConstraint *way_out(uint32_t loan) const;
    bool describe(uint32_t place, OwnedArray<char> &out) const
    {
        return describe_place(unit, flow, place, out);
    }

    Program &program;
    Unit &unit;
    const Flow &flow;
    RegionTable &table;
    const Type *closure;

    uint32_t loans = 0;
    /* the variables and temporaries that carry a loan, numbered from 1 */
    OwnedArray<uint32_t> number_of, carriers;
    BitTable carries, carries_dropped; /* by loan, of carriers */
    OwnedArray<bool> escapes;          /* by loan */
    FlowIndex behind;
    /* by block: at its end, at its end, and at its start */
    BitTable used_after, dropped_after, values_at, loans_at;
    bool changed = false; /* loans_at */
    /* those already reported: the event's place and the loan */
    struct Reported {
        uint32_t place = 0, loan = 0;
        Location at;
        Event kind = Event::Copy;
    };
    OwnedArray<Reported> reported;
};

/* ---- which variables carry which loan ---- */

void LoanCheck::find_carriers()
{
    loans = flow.loans.size();
    const uint32_t regions = table.regions.size();
    /* the constraints by the region that is longer */
    OwnedArray<uint32_t> first, shorter;
    first.resize(regions + 1);
    for (uint32_t &n : first)
        n = 0;
    const uint32_t constraints = table.constraints.size();
    for (uint32_t i = table.first_constraint; i < constraints; i++)
        first[table.constraints[i].longer + 1]++;
    for (uint32_t i = 0; i < regions; i++)
        first[i + 1] += first[i];
    shorter.resize(table.constraints.size());
    OwnedArray<uint32_t> next;
    for (uint32_t i = 0; i < regions; i++)
        next.push_back(first[i]);
    for (uint32_t i = table.first_constraint; i < constraints; i++) {
        const RegionConstraint &c = table.constraints[i];
        shorter[next[c.longer]++] = c.shorter;
    }

    BitTable reached;
    reached.size(loans, regions);
    escapes.resize(loans);
    OwnedArray<uint32_t> open;
    OwnedArray<bool> is_wanted;
    is_wanted.resize(regions);
    for (bool &one : is_wanted)
        one = false;
    for (uint32_t i = 1; i < loans; i++) {
        uint64_t *own = reached.of(i);
        BitTable::add(own, flow.loans[i].region);
        open.push_back(flow.loans[i].region);
        escapes[i] = false;
        while (!open.empty()) {
            const uint32_t region = open.back();
            open.pop_back();
            is_wanted[region] = true;
            if (table.is_outer(region))
                escapes[i] = true;
            for (uint32_t n = first[region]; n < first[region + 1]; n++) {
                if (BitTable::has(own, shorter[n]))
                    continue;
                BitTable::add(own, shorter[n]);
                open.push_back(shorter[n]);
            }
        }
    }

    const uint32_t places = flow.places.size();
    number_of.resize(places);
    carriers.push_back(0);
    for (uint32_t id = 0; id < places; id++) {
        number_of[id] = 0;
        const FlowPlace &p = flow.places[id];
        bool is_one = false;
        for (const uint32_t region : p.regions)
            is_one = is_one || (region < regions && is_wanted[region]);
        if (!is_one || p.parent || p.step == Step::Static)
            continue;
        number_of[id] = carriers.size();
        carriers.push_back(id);
    }
    carries.size(loans, carriers.size());
    carries_dropped.size(loans, carriers.size());
    for (uint32_t n = 1; n < carriers.size(); n++) {
        const FlowPlace &p = flow.places[carriers[n]];
        OwnedArray<uint32_t> dropped;
        table.dropped({.type = p.type, .regions = p.regions}, dropped);
        for (uint32_t i = 1; i < loans; i++) {
            const uint64_t *own = reached.of(i);
            for (const uint32_t region : p.regions)
                if (region < regions && BitTable::has(own, region))
                    BitTable::add(carries.of(i), n);
            for (const uint32_t region : dropped)
                if (region < regions && BitTable::has(own, region))
                    BitTable::add(carries_dropped.of(i), n);
        }
    }
}

/* ---- where they are used later ---- */

void LoanCheck::before(const FlowEvent &e, uint64_t *used,
                       uint64_t *dropped) const
{
    /* what it gives had no value before */
    uint32_t given = e.result;
    if (e.kind == Event::Set || e.kind == Event::Declare ||
        (e.kind == Event::Assign &&
         flow.places[e.place].step == Step::Variable))
        given = e.place;
    if (const uint32_t n = number_of[given]) {
        BitTable::remove(used, n);
        BitTable::remove(dropped, n);
    }
    const uint32_t root = number_of[root_of(e.place)];
    if (root && e.kind == Event::Dead) {
        BitTable::remove(used, root);
        BitTable::remove(dropped, root);
    }
    if (root && e.drops)
        BitTable::add(dropped, root);
    if (root && e.kind != Event::Dead && root_of(e.place) != given)
        BitTable::add(used, root);
    for (uint32_t i = 0; i < e.use_count; i++)
        if (const uint32_t n = number_of[flow.uses[e.first_use + i]])
            BitTable::add(used, n);
}

void LoanCheck::solve_uses()
{
    const uint32_t blocks = flow.blocks.size(), count = carriers.size();
    used_after.size(blocks, count);
    dropped_after.size(blocks, count);
    BitTable used, dropped;
    used.size(1, count);
    dropped.size(1, count);
    const FlowIndex in(flow, FlowIndex::By::To);
    bool changes = true;
    while (changes) {
        changes = false;
        for (uint32_t block = blocks; block-- > 0;) {
            const FlowBlock &b = flow.blocks[block];
            if (!b.is_reached)
                continue;
            used.copy(used.of(0), used_after.of(block));
            dropped.copy(dropped.of(0), dropped_after.of(block));
            for (uint32_t i = b.count; i-- > 0;)
                before(flow.events[b.first + i], used.of(0), dropped.of(0));
            for (uint32_t i = in.first[block]; i < in.first[block + 1]; i++) {
                const uint32_t from = in.blocks[i];
                changes = used.join(used_after.of(from), used.of(0)) || changes;
                changes = dropped.join(dropped_after.of(from), dropped.of(0)) ||
                          changes;
            }
        }
    }
}

/* the variables that may have a value */
void LoanCheck::value_after(const FlowEvent &e, uint64_t *values) const
{
    const uint32_t n = number_of[e.place];
    if (n && (e.kind == Event::Move || e.kind == Event::Declare ||
              e.kind == Event::Dead))
        BitTable::remove(values, n);
    if (n && (e.kind == Event::Set || e.kind == Event::Assign))
        BitTable::add(values, n);
}

void LoanCheck::solve_values()
{
    const uint32_t blocks = flow.blocks.size();
    values_at.size(blocks, carriers.size());
    BitTable values;
    values.size(1, carriers.size());
    bool changes = true;
    while (changes) {
        changes = false;
        for (uint32_t block = 0; block < blocks; block++) {
            const FlowBlock &b = flow.blocks[block];
            if (!b.is_reached)
                continue;
            values.copy(values.of(0), values_at.of(block));
            for (uint32_t i = 0; i < b.count; i++)
                value_after(flow.events[b.first + i], values.of(0));
            for (uint32_t i = behind.first[block]; i < behind.first[block + 1];
                 i++)
                changes =
                    values.join(values_at.of(behind.blocks[i]), values.of(0)) ||
                    changes;
        }
    }
}

/* ---- the loans ---- */

bool LoanCheck::is_live(uint32_t loan, const uint64_t *used,
                        const uint64_t *dropped, const uint64_t *values)
{
    if (escapes[loan])
        return true;
    const uint64_t *own = carries.of(loan);
    const uint64_t *own_dropped = carries_dropped.of(loan);
    for (uint32_t i = 0; i < carries.width; i++)
        if ((own[i] & used[i]) || (own_dropped[i] & dropped[i] & values[i]))
            return true;
    return false;
}

/* what is lent, `lent`, is a part of what is used, or that of it */
bool LoanCheck::conflicts(uint32_t lent, uint32_t used, Reach reach) const
{
    OwnedArray<uint32_t> of_lent, of_used;
    for (uint32_t id = lent; id; id = flow.places[id].parent)
        of_lent.push_back(id);
    for (uint32_t id = used; id; id = flow.places[id].parent)
        of_used.push_back(id);
    uint32_t common = 0;
    while (common < of_lent.size() && common < of_used.size()) {
        const uint32_t a = of_lent[of_lent.size() - 1 - common];
        const uint32_t b = of_used[of_used.size() - 1 - common];
        if (a != b) {
            if (!common)
                return false;
            const FlowPlace &p = flow.places[a], &q = flow.places[b];
            const Type *whole = TypeTable::known(flow.places[p.parent].type);
            const bool is_union =
                whole->is(Type::Kind::Adt) && whole->adt->is_union;
            if (p.step == Step::Field && q.step == Step::Field && !is_union)
                return false;
            if (p.step == Step::Element && q.step == Step::Element)
                return false;
            if (p.step == Step::Index && q.step == Step::Index &&
                SlicePart::of(p.number).is_apart(SlicePart::of(q.number)))
                return false;
            return true;
        }
        common++;
    }
    /* (all of what is lent is a part, or is what it is a part of) */
    for (uint32_t i = common; i < of_lent.size(); i++) {
        const FlowPlace &p = flow.places[of_lent[of_lent.size() - 1 - i]];
        const Type *whole = TypeTable::known(flow.places[p.parent].type);
        if (p.step == Step::Dereference) {
            if (reach == Reach::Shallow)
                return false;
            if (reach == Reach::Drop && !program.is_box(*whole))
                return false;
        }
        if (p.step == Step::Field && reach == Reach::Drop &&
            whole->is(Type::Kind::Adt) &&
            program.has_destructor(
                program.types.erase(flow.places[p.parent].type)))
            return true;
    }
    return true;
}

/* (what lends does not care) */
static bool says_nothing(const RegionConstraint &c)
{
    return c.cause == Cause::Other || c.cause == Cause::Usage;
}

const RegionConstraint *LoanCheck::way_out(uint32_t loan) const
{
    /* breadth first, back from the first region that is not the body's own */
    OwnedArray<uint32_t> by, open;
    by.resize(table.regions.size());
    for (uint32_t &one : by)
        one = 0;
    const uint32_t start = flow.loans[loan].region;
    open.push_back(start);
    for (uint32_t i = 0; i < open.size(); i++) {
        const uint32_t region = open[i];
        if (table.is_outer(region)) {
            const RegionConstraint *found = nullptr;
            for (uint32_t at = region; at != start;) {
                const RegionConstraint &c = table.constraints[by[at] - 1];
                const bool is_worse =
                    found &&
                    (says_nothing(*found) || (found->cause == Cause::Opaque &&
                                              c.cause == Cause::Argument));
                if (!found || c.cause == Cause::Return ||
                    (is_worse && !says_nothing(c)))
                    found = &c;
                at = c.longer;
            }
            return found;
        }
        for (uint32_t n = table.first_constraint; n < table.constraints.size();
             n++) {
            const RegionConstraint &c = table.constraints[n];
            if (c.longer != region || by[c.shorter] || c.shorter == start)
                continue;
            by[c.shorter] = n + 1;
            open.push_back(c.shorter);
        }
    }
    return nullptr;
}

bool LoanCheck::is_closure_given(uint32_t at) const
{
    while (at < flow.events.size() && flow.events[at].kind == Event::Dead)
        at++;
    /* (into a temporary, and from there) */
    while (at < flow.events.size() && flow.events[at].kind == Event::Set &&
           flow.places[flow.events[at].place].step == Step::Temporary)
        at++;
    if (at >= flow.events.size())
        return false;
    const FlowEvent &e = flow.events[at];
    return (e.kind == Event::Move || e.kind == Event::Copy) && e.is_implicit &&
           TypeTable::known(flow.places[e.place].type)->is(Type::Kind::Closure);
}

/* a variable or temporary ends while it is lent */
void LoanCheck::report_dead(uint32_t at, uint32_t loan)
{
    const FlowEvent &e = flow.events[at];
    const FlowLoan &lent = flow.loans[loan];
    const FlowPlace &p = flow.places[root_of(lent.place)];
    const RegionConstraint *out = nullptr;
    if (escapes[loan])
        out = way_out(loan);
    OwnedArray<char> name;
    const bool has_name = describe(lent.place, name);
    name.push_back('\0');
    /* (what is behind a destructor that is not run yet) */
    for (uint32_t id = lent.place; id != e.place; id = flow.places[id].parent) {
        const FlowPlace &part = flow.places[id];
        const Type *whole = TypeTable::known(flow.places[part.parent].type);
        if (e.drops && part.step == Step::Field && whole->is(Type::Kind::Adt) &&
            program.has_destructor(
                program.types.erase(flow.places[part.parent].type))) {
            unit.error(lent.at, "E0713",
                       "borrow may still be in use when destructor runs");
            return;
        }
    }
    bool is_left =
        out && !says_nothing(*out) && out->cause != Cause::Assignment;
    if (is_left && out->cause == Cause::Opaque)
        is_left = out->at.at == lent.at.at;
    const char *around = "block";
    if (out)
        around = "function";
    if (lent.is_captured && (is_left || is_closure_given(at))) {
        unit.error(lent.at, "E0373",
                   "closure may outlive the current %s, but it borrows `%s`, "
                   "which is owned by the current %s",
                   around, name.data(), around);
        return;
    }
    if (out && out->cause == Cause::Return) {
        const char *what = "local variable";
        if (p.step == Step::Temporary)
            what = "temporary value";
        const char *how = "value referencing";
        if (out->at.at == lent.at.at)
            how = "reference to";
        if (p.step == Step::Temporary)
            unit.error(out->at, "E0515", "cannot return %s %s", how, what);
        else
            unit.error(out->at, "E0515", "cannot return %s %s `%s`", how, what,
                       name.data());
        return;
    }
    if (p.step == Step::Temporary) {
        unit.error(p.at, "E0716", "temporary value dropped while borrowed");
        return;
    }
    /* (what the closure has from outside gets it) */
    if (out && out->cause == Cause::Assignment)
        for (const uint32_t region : table.captured_regions)
            if (region == out->shorter) {
                unit.error(out->at, "E0521",
                           "borrowed data escapes outside of closure");
                return;
            }
    Location shown = lent.at;
    if (lent.is_captured)
        shown = lent.used_at;
    if (has_name)
        unit.error(shown, "E0597", "`%s` does not live long enough",
                   name.data());
    else
        unit.error(shown, "E0597", "borrowed value does not live long enough");
}

void LoanCheck::report(uint32_t at, uint32_t loan)
{
    const FlowEvent &e = flow.events[at];
    const FlowLoan &lent = flow.loans[loan];
    for (const Reported &other : reported)
        if ((other.place == e.place && other.at.at == e.at.at &&
             other.at.expansion == e.at.expansion &&
             !(e.kind == Event::Assign && other.kind == Event::Copy &&
               is_behind(e.place))) ||
            (e.kind == Event::Dead && other.loan == loan &&
             flow.places[e.place].step != Step::Static))
            return;
    reported.push_back(
        {.place = e.place, .loan = loan, .at = e.at, .kind = e.kind});
    if (e.kind == Event::Dead) {
        report_dead(at, loan);
        return;
    }
    OwnedArray<char> name;
    if (!describe(e.place, name)) {
        name.clear();
        for (const char *text = "value"; *text; text++)
            name.push_back(*text);
    }
    name.push_back('\0');
    const char *code = "E0503";
    const char *text = "cannot use `%s` because it was mutably borrowed";
    switch (e.kind) {
    case Event::Borrow:
        code = "E0502";
        text = "cannot borrow `%s` as immutable because it is also borrowed as "
               "mutable";
        break;
    case Event::Change:
    case Event::Activate:
        code = "E0499";
        text = "cannot borrow `%s` as mutable more than once at a time";
        if (!lent.is_mutable) {
            code = "E0502";
            text = "cannot borrow `%s` as mutable because it is also borrowed "
                   "as immutable";
        }
        break;
    case Event::Move:
        code = "E0505";
        text = "cannot move out of `%s` because it is borrowed";
        break;
    case Event::Assign:
        code = "E0506";
        text = "cannot assign to `%s` because it is borrowed";
        break;
    default:
        break;
    }
    const bool is_unique = e.loan && flow.loans[e.loan].is_unique;
    const bool borrows = e.kind == Event::Borrow || e.kind == Event::Change ||
                         e.kind == Event::Activate;
    if (is_unique) {
        code = "E0500";
        text = "closure requires unique access to `%s` but it is already "
               "borrowed";
    }
    if (is_unique && lent.is_unique) {
        code = "E0524";
        text = "two closures require unique access to `%s` at the same time";
    } else if (borrows && lent.is_unique) {
        code = "E0501";
        text = "cannot borrow `%s` as mutable because previous closure "
               "requires unique access";
        if (e.kind == Event::Borrow)
            text = "cannot borrow `%s` as immutable because previous closure "
                   "requires unique access";
    }
    unit.error(e.at, code, text, name.data());
}

/* there: the loans that are there before the event */
void LoanCheck::check(uint32_t at, const uint64_t *there)
{
    const FlowEvent &e = flow.events[at];
    Reach reach = Reach::Deep;
    bool writes = false;
    switch (e.kind) {
    case Event::Copy:
    case Event::Borrow:
        break;
    case Event::Look:
        if (!e.is_test)
            return;
        reach = Reach::Shallow;
        break;
    case Event::Change:
    case Event::Activate:
    case Event::Move:
        writes = true;
        break;
    case Event::Assign:
    case Event::Dead:
        writes = true;
        reach = Reach::Shallow;
        if (e.drops)
            reach = Reach::Drop;
        break;
    default:
        return;
    }
    if (!e.place)
        return;
    const uint32_t root = root_of(e.place);
    for (uint32_t i = 1; i < loans; i++) {
        /* (one of the time before in a loop is another) */
        if (!BitTable::has(there, i) ||
            (i == e.loan && e.kind == Event::Activate))
            continue;
        const FlowLoan &lent = flow.loans[i];
        if (root_of(lent.place) != root)
            continue;
        const bool is_active =
            !lent.is_receiver || at < lent.event || at >= lent.active_from;
        const bool is_mutable = lent.is_mutable && is_active;
        if (!writes && !is_mutable)
            continue;
        if (e.is_kept && !lent.is_mutable)
            continue;
        if (!conflicts(lent.place, e.place, reach))
            continue;
        report(at, i);
        return;
    }
}

/* a block from its start; reports: with what is wrong */
/* the body is of a coroutine that may move while it stands still */
bool LoanCheck::is_moving() const
{
    if (!closure || !closure->is_coroutine() ||
        closure->closure->expression->is_static)
        return false;
    const Coroutine how = closure->closure->coroutine;
    return how == Coroutine::Gen || how == Coroutine::Yielding;
}

/* the place is in the coroutine itself */
bool LoanCheck::is_own(uint32_t place) const
{
    if (is_behind(place))
        return false;
    const FlowPlace &root = flow.places[root_of(place)];
    if (root.step == Step::Temporary)
        return !root.is_promoted;
    if (root.step != Step::Variable)
        return false;
    bool is_lent = false;
    for (const Capture &c : closure->closure->captures)
        is_lent = is_lent || (c.is_reference &&
                              (root.local == c.local || root.local == c.held));
    return !is_lent;
}

/* a coroutine that may move stops before the event: nothing in it is lent */
void LoanCheck::check_stop(uint32_t block, uint32_t at, const uint64_t *there)
{
    for (const FlowStop &s : flow.stops) {
        if (s.block != block || s.event != at)
            continue;
        for (uint32_t i = 1; i < loans; i++) {
            const FlowLoan &lent = flow.loans[i];
            if (!BitTable::has(there, i) || !is_own(lent.place))
                continue;
            const char *what = "coroutine";
            if (closure->closure->coroutine == Coroutine::Gen)
                what = "`gen` block";
            unit.error(lent.at, "E0626",
                       "borrow may still be in use when %s yields", what);
        }
    }
}

void LoanCheck::walk(uint32_t block, bool reports)
{
    const FlowBlock &b = flow.blocks[block];
    /* the variables used after each event, found from the end */
    BitTable used, dropped, values, there;
    used.size(b.count + 1, carriers.size());
    dropped.size(b.count + 1, carriers.size());
    values.size(1, carriers.size());
    there.size(1, loans);
    used.copy(used.of(b.count), used_after.of(block));
    dropped.copy(dropped.of(b.count), dropped_after.of(block));
    for (uint32_t i = b.count; i-- > 0;) {
        used.copy(used.of(i), used.of(i + 1));
        dropped.copy(dropped.of(i), dropped.of(i + 1));
        before(flow.events[b.first + i], used.of(i), dropped.of(i));
    }
    values.copy(values.of(0), values_at.of(block));
    there.copy(there.of(0), loans_at.of(block));
    /* (one that is used only where another way out of a block leads) */
    for (uint32_t n = 1; n < loans; n++)
        if (BitTable::has(there.of(0), n) &&
            !is_live(n, used.of(0), dropped.of(0), values.of(0)))
            BitTable::remove(there.of(0), n);
    for (uint32_t i = 0; i < b.count; i++) {
        const FlowEvent &e = flow.events[b.first + i];
        if (reports && is_moving())
            check_stop(block, b.first + i, there.of(0));
        if (reports)
            check(b.first + i, there.of(0));
        /* what is assigned to is not what was lent any more */
        if (e.kind == Event::Assign || e.kind == Event::Dead ||
            e.kind == Event::Declare)
            for (uint32_t n = 1; n < loans; n++) {
                if (!BitTable::has(there.of(0), n))
                    continue;
                uint32_t id = flow.loans[n].place;
                while (id && id != e.place)
                    id = flow.places[id].parent;
                /* (of an array it may be another element) */
                bool is_same = id != 0;
                for (uint32_t of = id; of; of = flow.places[of].parent)
                    is_same = is_same && flow.places[of].step != Step::Index;
                if (is_same)
                    BitTable::remove(there.of(0), n);
            }
        value_after(e, values.of(0));
        if (e.loan && e.kind != Event::Activate)
            BitTable::add(there.of(0), e.loan);
        for (uint32_t n = 1; n < loans; n++)
            if (BitTable::has(there.of(0), n) &&
                !is_live(n, used.of(i + 1), dropped.of(i + 1), values.of(0)))
                BitTable::remove(there.of(0), n);
    }
    if (reports && is_moving())
        check_stop(block, b.first + b.count, there.of(0));
    if (reports)
        return;
    for (uint32_t i = behind.first[block]; i < behind.first[block + 1]; i++)
        if (there.join(loans_at.of(behind.blocks[i]), there.of(0)))
            changed = true;
}

void LoanCheck::solve_loans()
{
    loans_at.size(flow.blocks.size(), loans);
    changed = true;
    while (changed) {
        changed = false;
        for (uint32_t block = 0; block < flow.blocks.size(); block++)
            if (flow.blocks[block].is_reached)
                walk(block, false);
    }
}

void LoanCheck::run()
{
    find_carriers();
    solve_uses();
    solve_values();
    solve_loans();
    for (uint32_t block = 0; block < flow.blocks.size(); block++)
        if (flow.blocks[block].is_reached)
            walk(block, true);
}

} // namespace

bool SlicePart::is_apart(const SlicePart &other) const
{
    if (kind == Kind::Any || other.kind == Kind::Any)
        return false;
    if (kind > other.kind)
        return other.is_apart(*this);
    const uint32_t shortest = std::max(least, other.least);
    if (kind == Kind::FromStart && other.kind == Kind::FromStart)
        return first != other.first;
    if (kind == Kind::FromEnd && other.kind == Kind::FromEnd)
        return last != other.last;
    if (kind == Kind::FromStart && other.kind == Kind::FromEnd)
        return first < shortest - other.last;
    if (kind == Kind::FromStart)
        return first < other.first;
    if (kind == Kind::FromEnd)
        return last <= other.last;
    return false;
}

void check_loans(Program &program, const Flow &flow, RegionTable &regions,
                 const Type *closure)
{
    if (flow.loans.size() < 2)
        return;
    LoanCheck(program, flow, regions, closure).run();
}

} // namespace rust

} // extern "C++"
