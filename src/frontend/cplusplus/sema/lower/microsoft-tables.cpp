/*
 * microsoft-tables.cpp: see microsoft-tables.h.
 */
module;

#include <algorithm>
#include <ranges>
#include <stdint.h>
#include <utility>
#include "common/fail.h"

module cplusplus;

import :internal;
import :lower;
import :model;

extern "C++" {

namespace cplusplus::sema
{

static int64_t whole_offset(Class c, const SubobjectPlace &place)
{
    uint64_t offset = place.within;
    if (place.in)
        offset += c.virtual_base(*place.in)->offset;
    return static_cast<int64_t>(offset);
}

/* ---- the table pointers of a class ---- */

/* the base whose pointer to a vbtable `c` shares */
static Optional<Class> base_table_sharer(Class c)
{
    for (BaseClass base : c.bases())
        if (!base.virtual_ && base.base.has_virtual_bases())
            return base.base;
    return none_value;
}

void MicrosoftTables::append(ClassSteps &list, Class c)
{
    steps.append({.of = c, .before = list});
    list.last = steps.size();
}

bool MicrosoftTables::same(ClassSteps a, ClassSteps b) const
{
    while (a.last != b.last) {
        if (!a.last || !b.last ||
            !(steps[a.last - 1].of == steps[b.last - 1].of))
            return false;
        a = steps[a.last - 1].before;
        b = steps[b.last - 1].before;
    }
    return true;
}

void MicrosoftTables::classes(ClassSteps list, OwnedArray<Class> &out) const
{
    for (; list.last; list = steps[list.last - 1].before)
        out.append(steps[list.last - 1].of);
    std::reverse(out.begin(), out.end());
}

void MicrosoftTables::function_tables(Class c, OwnedArray<TablePointer> &out)
{
    pointers_of(c, functions, out);
}

void MicrosoftTables::base_tables(Class c, OwnedArray<TablePointer> &out)
{
    pointers_of(c, bases, out);
}

void MicrosoftTables::pointers_of(Class c, Known &known,
                                  OwnedArray<TablePointer> &out)
{
    uint32_t key = c.index().hashed();
    if (auto run = kept_in(known.runs, key)) {
        for (uint32_t i = 0; i < run->count; i++)
            out.append(known.pointers[run->first + i]);
        return;
    }
    find_pointers(c, known, out);
    known.runs[key] = {.first = known.pointers.size(), .count = out.size()};
    for (const TablePointer &found : out)
        known.pointers.append(found);
}

/* the class's own pointer, then its bases', each virtual base's once */
void MicrosoftTables::find_pointers(Class c, Known &known,
                                    OwnedArray<TablePointer> &out)
{
    Optional<Class> shared = c.primary_base();
    bool own = c.has_leading_table_pointer();
    if (known.of_bases) {
        shared = base_table_sharer(c);
        own = c.has_virtual_bases();
    }
    if (own && !shared)
        out.append({.introducer = c, .holder = c, .next_named = c});
    IndexSet<DeclarationIndex> seen;
    for (BaseClass base : c.bases()) {
        if (!base.base.is_dynamic() ||
            (base.virtual_ && seen.contains(base.base.index())))
            continue;
        OwnedArray<TablePointer> inherited;
        pointers_of(base.base, known, inherited);
        for (TablePointer pointer : inherited) {
            bool repeated = false;
            for (uint32_t at = pointer.virtual_bases.last; at;
                 at = steps[at - 1].before.last)
                repeated = repeated || seen.contains(steps[at - 1].of.index());
            if (repeated)
                continue;
            uint32_t named = pointer.named.last;
            if (!named || !(steps[named - 1].of == base.base))
                pointer.next_named = base.base;
            if (pointer.holder == base.base && shared && *shared == base.base &&
                !base.virtual_)
                pointer.holder = c;
            if (base.virtual_) {
                append(pointer.virtual_bases, base.base);
                if (!pointer.in)
                    pointer.in = base.base;
            } else if (!pointer.in) {
                pointer.within += base.offset;
            }
            out.append(pointer);
        }
        if (base.virtual_)
            seen.insert(base.base.index());
        for (BaseClass inner : base.base.virtual_bases())
            seen.insert(inner.base.index());
    }
    while (name_apart(out)) {
    }
}

/* the tables that would have one name are named by one base more */
bool MicrosoftTables::name_apart(OwnedArray<TablePointer> &pointers)
{
    OwnedArray<uint32_t> alike;
    for (uint32_t i = 0; i < pointers.size(); i++) {
        bool found = false;
        for (uint32_t k = 0; k < pointers.size(); k++)
            found =
                found || (i != k && same(pointers[i].named, pointers[k].named));
        if (found)
            alike.append(i);
    }
    bool changed = false;
    for (uint32_t i : alike) {
        TablePointer &pointer = pointers[i];
        if (!pointer.next_named)
            continue;
        append(pointer.named, *pointer.next_named);
        pointer.next_named = none_value;
        changed = true;
    }
    return changed;
}

uint32_t MicrosoftTables::base_index(Class c, Class base)
{
    auto shared = base_table_sharer(c);
    uint32_t index = 1;
    if (shared) {
        if (shared->virtual_base(base))
            return base_index(*shared, base);
        index += shared->virtual_bases().size();
    }
    OwnedArray<Class> order;
    construction_order(c, order);
    for (Class each : order) {
        if (each == base)
            return index;
        if (!shared || !shared->virtual_base(each))
            index++;
    }
    VBUG("a virtual base without an entry in the virtual base table");
}

/* ---- the entries of a vftable ---- */

/* the virtual function of `c` that `member` is or overrides, as `c`
   declares it: its implicit destructor too */
static Optional<VirtualMember> declared_in(Class c, const VirtualMember &member)
{
    VirtualMember found{.function = none_value,
                        .destructor = member.destructor,
                        .at = {.of = c}};
    if (member.destructor) {
        if (!c.virtual_destructor_slot())
            return none_value;
        found.function = c.destructor();
        return found;
    }
    found.function = same_virtual_function(c, *member.function);
    if (!found.function)
        return none_value;
    return found;
}

/* a base class of `c` declares the function too */
static bool overrides(Class c, const VirtualMember &member)
{
    bool found = false;
    for (BaseClass base : c.bases())
        if (!found && base.base.is_polymorphic())
            found =
                declared_in(base.base, member) || overrides(base.base, member);
    return found;
}

/* the least offset of the subobjects, in the one of class `at` at `offset`,
   of the classes that first declare `member`: where a table with it expects
   `this` */
struct FirstDeclared {
    const VirtualMember &member;
    /* the final overrider's class, whose own layout places its virtual
       bases, and where it is */
    Class overrider;
    int64_t start = 0;
    Optional<int64_t> least;
    IndexSet<DeclarationIndex> met;

    void in(Class at, int64_t offset, Optional<int64_t> virtually)
    {
        for (BaseClass base : at.bases()) {
            if (!base.base.is_polymorphic())
                continue;
            int64_t place = offset + static_cast<int64_t>(base.offset);
            Optional<int64_t> last = virtually;
            if (base.virtual_) {
                if (!met.insert(base.base.index()))
                    continue;
                place = start + static_cast<int64_t>(
                                    overrider.virtual_base(base.base)->offset);
                last = place;
            }
            if (!declared_in(base.base, member) ||
                overrides(base.base, member)) {
                in(base.base, place, last);
                continue;
            }
            /* (a destructor's is the whole object, or its virtual base) */
            if (member.destructor)
                place = last.value_or(start);
            least = std::min(least.value_or(place), place);
        }
    }
};

class MicrosoftTables::Builder
{
  public:
    Builder(Class whole, const TablePointer &pointer)
        : whole(whole), pointer(pointer),
          pointer_at(whole_offset(whole, pointer.place()))
    {
    }
    bool build()
    {
        if (!find_path())
            return false;
        functions({.of = whole, .in = none_value, .within = 0}, 0);
        return true;
    }

    OwnedArray<FunctionTableEntry> entries;
    /* a function met on the way, and the entry it is called through */
    struct Met {
        VirtualMember member;
        uint32_t index = 0;
        /* a later one's result is another class's: it has its own entry */
        bool shadowed = false;
        bool own_result = false;
    };
    OwnedArray<Met> met;

  private:
    using Path = OwnedArray<SubobjectPlace>;
    /* the paths from the class to the pointer's introducer, one behind
       another: where each ends */
    struct Paths {
        OwnedArray<SubobjectPlace> places;
        OwnedArray<uint32_t> ends;
        CheckedSpan<const SubobjectPlace> operator[](uint32_t i) const
        {
            uint32_t first = 0;
            if (i)
                first = ends[i - 1];
            return {places.data() + first, ends[i] - first};
        }
    };
    void paths_from(const SubobjectPlace &at, Path &walked, Paths &out) const;
    static bool redundant(const Paths &paths, uint32_t which);
    void covariant_overriders(CheckedSpan<const SubobjectPlace> along,
                              OwnedArray<Function> &out) const;
    bool find_path();
    void functions(const SubobjectPlace &at, uint32_t depth);
    void function(const VirtualMember &member);
    MicrosoftThunk this_adjustment(const VirtualMember &last, bool displaced);
    static void in_order(const SubobjectPlace &at,
                         OwnedArray<VirtualMember> &out);
    Optional<uint32_t> nearest_overridden(const VirtualMember &member,
                                          bool &overridden) const;

    Class whole;
    const TablePointer &pointer;
    int64_t pointer_at;
    Path path;
    OwnedArray<Class> visited;
};

void MicrosoftTables::Builder::paths_from(const SubobjectPlace &at,
                                          Path &walked, Paths &out) const
{
    if (at == pointer.place()) {
        for (const SubobjectPlace &each : walked)
            out.places.append(each);
        out.ends.append(out.places.size());
        return;
    }
    for (BaseClass base : at.of.bases()) {
        if (!base.base.is_polymorphic())
            continue;
        SubobjectPlace inner = base_place(at, base);
        walked.append(inner);
        paths_from(inner, walked, out);
        walked.resize(walked.size() - 1);
    }
}

/* each of its subobjects is on another path */
bool MicrosoftTables::Builder::redundant(const Paths &paths, uint32_t which)
{
    for (uint32_t i = 0; i < paths.ends.size(); i++) {
        if (i == which || (i > which && paths[i].size() == paths[which].size()))
            continue;
        bool all = true;
        for (const SubobjectPlace &place : paths[which]) {
            bool found = false;
            for (const SubobjectPlace &other : paths[i])
                found = found || other == place;
            all = all && found;
        }
        if (all)
            return true;
    }
    return false;
}

/* the overriders on a path of the introducer's functions that return a
   pointer to another place */
void MicrosoftTables::Builder::covariant_overriders(
    CheckedSpan<const SubobjectPlace> along, OwnedArray<Function> &out) const
{
    Class top = along[0].of;
    SubobjectPlace place{.of = top, .in = none_value, .within = 0};
    for (uint32_t i = 1; i < along.size(); i++)
        for (BaseClass base : place.of.bases())
            if (base.base == along[i].of) {
                place = base_place(place, base);
                break;
            }
    OwnedArray<VirtualMember> members;
    virtual_members(place, members);
    for (const VirtualMember &member : members) {
        if (member.destructor)
            continue;
        VirtualMember last = final_overrider(top, member);
        if (!return_adjustment(*last.function, *member.function).needed)
            continue;
        bool on_path = false;
        for (const SubobjectPlace &each : along)
            on_path = on_path || each.of == last.at.of;
        if (on_path)
            out.append_unique(*last.function);
    }
}

static bool is_part(const OwnedArray<Function> &of,
                    const OwnedArray<Function> &part)
{
    bool all = true;
    for (const Function &each : part)
        all = all && of.contains(each);
    return all;
}

/* the way to the introducer whose classes the table is made of; of several,
   the one with the most overriders that return something else */
bool MicrosoftTables::Builder::find_path()
{
    Paths paths;
    Path walked;
    paths_from({.of = whole, .in = none_value, .within = 0}, walked, paths);
    uint32_t count = 0;
    OwnedArray<uint32_t> left;
    for (uint32_t i = 0; i < paths.ends.size(); i++)
        if (!redundant(paths, i)) {
            left.append(i);
            count++;
        }
    uint32_t chosen = left[0];
    OwnedArray<Function> most;
    for (uint32_t i : left) {
        if (count == 1)
            break;
        OwnedArray<Function> found;
        covariant_overriders(paths[i], found);
        if (is_part(most, found))
            continue;
        if (!is_part(found, most))
            return false;
        chosen = i;
        most = std::move(found);
    }
    for (const SubobjectPlace &each : paths[chosen])
        path.append(each);
    return true;
}

/* the class's virtual functions: grouped by name, in the order the names are
   first declared in, and in a group the last declared first */
void MicrosoftTables::Builder::in_order(const SubobjectPlace &at,
                                        OwnedArray<VirtualMember> &out)
{
    OwnedArray<VirtualMember> members;
    virtual_members(at, members);
    struct Position {
        uint32_t name = 0, member = 0;
    };
    OwnedArray<Position> order;
    for (uint32_t i = 0; i < members.size(); i++) {
        Position position{.name = UINT32_MAX, .member = i};
        if (auto f = members[i].function) {
            position.name = 0;
            for (Declaration d : at.of.members()) {
                auto other = d.as_function();
                bool conversion = other && f->name().is_conversion() &&
                                  other->name().is_conversion() &&
                                  !(other->return_type() == f->return_type());
                if (d.name() == f->name() && !conversion)
                    break;
                position.name++;
            }
        }
        order.append(position);
    }
    std::sort(order.begin(), order.end(), [](Position a, Position b) {
        if (a.name != b.name)
            return a.name < b.name;
        return a.member > b.member;
    });
    for (Position position : order)
        out.append(members[position.member]);
}

/* what is already in the table of `member`'s bases, the nearest first, that
   it overrides: its place in `met`, or none where that is in another table */
Optional<uint32_t>
MicrosoftTables::Builder::nearest_overridden(const VirtualMember &member,
                                             bool &overridden) const
{
    for (Class base : std::views::reverse(visited)) {
        auto found = declared_in(base, member);
        if (!found)
            continue;
        overridden = true;
        for (uint32_t i = 0; i < met.size(); i++)
            if (met[i].member.at.of == base &&
                met[i].member.function == found->function &&
                met[i].member.destructor == member.destructor)
                return i;
        return none_value;
    }
    return none_value;
}

/* what a table's function is given as `this` is where the pointer to the
   table is; `last` expects the first subobject whose class declares it.
   While the object is made or destroyed a virtual base is not where the
   overrider's class has it: the vtordisp before it says how far off */
MicrosoftThunk
MicrosoftTables::Builder::this_adjustment(const VirtualMember &last,
                                          bool displaced)
{
    int64_t start = whole_offset(whole, last.at);
    FirstDeclared first{
        .member = last, .overrider = last.at.of, .start = start};
    first.in(last.at.of, start, none_value);
    int64_t expected = first.least.value_or(start);
    MicrosoftThunk made{.this_constant = expected - pointer_at};
    if (!displaced || !pointer.in)
        return made;
    BaseClass base = *whole.virtual_base(*pointer.in);
    if (!base.construction_displacement ||
        (last.at.in && *last.at.in == *pointer.in))
        return made;
    auto base_at = static_cast<int64_t>(base.offset);
    made.displacement = static_cast<int32_t>(base_at - pointer_at - 4);
    if (last.at.of == whole || !last.at.in)
        return made;
    made.base_table =
        static_cast<int32_t>(pointer_at - whole.base_table_pointer());
    made.base_entry = static_cast<int32_t>(4 * base_index(whole, *last.at.in));
    /* (from the start of that virtual base; clang counts from the overrider's
       class in it, and is wrong where that is further in) */
    made.this_constant =
        expected -
        static_cast<int64_t>(whole.virtual_base(*last.at.in)->offset);
    return made;
}

/* the subobject at `at` is on the way to the pointer: the functions of the
   next one on it, then its own */
void MicrosoftTables::Builder::functions(const SubobjectPlace &at,
                                         uint32_t depth)
{
    Optional<SubobjectPlace> next = primary_place(at);
    if (depth < path.size())
        next = path[depth];
    if (next) {
        functions(*next, depth + 1);
        visited.append(next->of);
    }
    OwnedArray<VirtualMember> members;
    in_order(at, members);
    for (const VirtualMember &member : members) {
        /* [impl.clang]: an immediate function, which nothing calls through
           the table, has no slot (a destructor is none, [dcl.constexpr]/2) */
        if (member.function &&
            member.function->constexpr_kind() == ConstexprKind::Consteval)
            continue;
        function(member);
    }
}

void MicrosoftTables::Builder::function(const VirtualMember &member)
{
    VirtualMember last = final_overrider(whole, member);
    bool itself = last.at == member.at && last.function == member.function;
    bool overridden = false;
    auto found = nearest_overridden(member, overridden);
    if (overridden && !found)
        return;
    MicrosoftThunk thunk = this_adjustment(last, overridden || !itself);
    Optional<Function> covariant_of;
    bool own_result = false;
    if (found) {
        Met &earlier = met[*found];
        own_result =
            earlier.own_result ||
            (member.function && earlier.member.function && !member.destructor &&
             return_adjustment(*member.function, *earlier.member.function)
                 .needed);
        if (!own_result) {
            earlier.member = member;
            return;
        }
        earlier.shadowed = true;
        if (!itself || !(thunk == MicrosoftThunk{}))
            covariant_of = member.function;
    } else if (whole_offset(whole, member.at) != pointer_at ||
               overrides(member.at.of, member)) {
        /* (of another table) */
        return;
    }
    met.append(
        {.member = member, .index = entries.size(), .own_result = own_result});
    if (member.function && last.function && !member.destructor &&
        !last.function->is_pure()) {
        ReturnAdjustment result =
            return_adjustment(*last.function, *member.function);
        if (result.needed) {
            covariant_of = member.function;
            thunk.result_constant =
                static_cast<int64_t>(result.found.first_offset);
            for (BaseClass base : result.from->virtual_bases())
                if (result.found.virtual_base == base.base.index()) {
                    thunk.result_table = result.from->base_table_pointer();
                    thunk.result_index = base_index(*result.from, base.base);
                }
        }
    }
    entries.append(
        {.overrider = last, .thunk = thunk, .covariant_of = covariant_of});
}

bool MicrosoftTables::entries(Class c, const TablePointer &pointer,
                              OwnedArray<FunctionTableEntry> &out)
{
    Builder builder(c, pointer);
    bool made = builder.build();
    out = std::move(builder.entries);
    return made;
}

Optional<VirtualSlot> MicrosoftTables::slot(Class c,
                                            Optional<Function> function)
{
    uint32_t key = c.index().hashed();
    if (function)
        key = function->index().hashed();
    if (auto known = kept_in(slots, key))
        return known;
    /* (the one in the first of the object's tables that have it) */
    OwnedArray<TablePointer> pointers;
    function_tables(c, pointers);
    std::sort(pointers.begin(), pointers.end(),
              [c](const TablePointer &a, const TablePointer &b) {
                  return whole_offset(c, a.place()) <
                         whole_offset(c, b.place());
              });
    for (const TablePointer &pointer : pointers) {
        Builder builder(c, pointer);
        if (!builder.build())
            continue;
        for (const Builder::Met &met : builder.met) {
            if (met.shadowed || !(met.member.at.of == c))
                continue;
            uint32_t at = c.index().hashed();
            if (met.member.function)
                at = met.member.function->index().hashed();
            if (!kept_in(slots, at))
                slots[at] = {.in = pointer.in,
                             .within = pointer.within,
                             .index = met.index};
        }
    }
    return kept_in(slots, key);
}

} // namespace cplusplus::sema

} // extern "C++"
