/*
 * placeholders.cpp: what is said of a `for<'a>` holds for each 'a.
 *
 * Where a type is used as `for<'a> fn(&'a u8)`, or something has to be a
 * `for<'a> A<'a>`, 'a is a region of its own, a placeholder, which nothing is
 * known of.  So it outlives no other one, and no other one outlives it but
 * 'static.  Only what is found for this 'a, which are the regions that are made
 * after it, may be the same as it is.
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

class PlaceholderCheck
{
  public:
    PlaceholderCheck(Unit &of, RegionTable &regions) : unit(of), table(regions)
    {
    }
    void run();

  private:
    static constexpr uint32_t none = UINT32_MAX;

    /* the constraints of a region, as a list each way */
    void add(uint32_t constraint);
    /* one that a placeholder leads to and must not; none: there is none */
    uint32_t follow(uint32_t placeholder);
    /* those from before that lead to it outlive all there is.  one that is known
       not to; none: there is none */
    uint32_t raise(uint32_t placeholder);
    void report(uint32_t placeholder, Location at);
    /* the constraint next to the placeholder on the way to `to` */
    Location beside(uint32_t placeholder, uint32_t to, bool is_above) const;
    void open(uint32_t region, uint32_t constraint);
    void close();

    Unit &unit;
    RegionTable &table;
    OwnedArray<uint32_t> longer, shorter;           /* first of a region */
    OwnedArray<uint32_t> next_longer, next_shorter; /* of a constraint */
    OwnedArray<uint32_t> by, opened;
    OwnedArray<Location> reported;
};

void PlaceholderCheck::add(uint32_t constraint)
{
    const RegionConstraint &c =
        table.constraints[table.first_constraint + constraint];
    next_shorter.push_back(shorter[c.longer]);
    shorter[c.longer] = constraint;
    next_longer.push_back(longer[c.shorter]);
    longer[c.shorter] = constraint;
}

void PlaceholderCheck::open(uint32_t region, uint32_t constraint)
{
    if (by[region] != none)
        return;
    by[region] = constraint;
    opened.push_back(region);
}

void PlaceholderCheck::close()
{
    for (const uint32_t region : opened)
        by[region] = none;
    opened.clear();
}

uint32_t PlaceholderCheck::follow(uint32_t placeholder)
{
    opened.push_back(placeholder);
    by[placeholder] = 0;
    uint32_t next = 0;
    while (next < opened.size()) {
        const uint32_t at = opened[next++];
        const Region::Kind kind = table.regions[at].kind;
        if (at != placeholder && kind != Region::Kind::Parameter &&
            (kind != Region::Kind::Found || at < placeholder))
            return at;
        for (uint32_t n = shorter[at]; n != none; n = next_shorter[n])
            open(table.constraints[table.first_constraint + n].shorter, n);
    }
    return none;
}

uint32_t PlaceholderCheck::raise(uint32_t placeholder)
{
    opened.push_back(placeholder);
    by[placeholder] = 0;
    uint32_t next = 0;
    while (next < opened.size()) {
        const uint32_t at = opened[next++];
        for (uint32_t n = longer[at]; n != none; n = next_longer[n])
            open(table.constraints[table.first_constraint + n].longer, n);
    }
    for (const uint32_t region : opened) {
        const Region::Kind kind = table.regions[region].kind;
        if (kind == Region::Kind::Named)
            return region;
        if (region >= placeholder || kind != Region::Kind::Found)
            continue;
        const RegionConstraint &why =
            table.constraints[table.first_constraint + by[region]];
        table.constraints.push_back({.longer = region,
                                     .shorter = static_region,
                                     .at = why.at,
                                     .cause = why.cause});
        add(table.constraints.size() - 1 - table.first_constraint);
    }
    return none;
}

Location PlaceholderCheck::beside(uint32_t placeholder, uint32_t to,
                                  bool is_above) const
{
    Location at;
    for (uint32_t region = to; region != placeholder;) {
        const RegionConstraint &c =
            table.constraints[table.first_constraint + by[region]];
        at = c.at;
        region = c.longer;
        if (is_above)
            region = c.shorter;
    }
    return at;
}

void PlaceholderCheck::report(uint32_t placeholder, Location at)
{
    /* (once is enough) */
    table.regions[placeholder].kind = Region::Kind::Found;
    const Trait *of = table.regions[placeholder].of;
    if (!of) {
        unit.error(at, "E0308",
                   "mismatched types: one type is more general than the other");
        return;
    }
    for (const Location &other : reported)
        if (other.at == at.at && other.expansion == at.expansion)
            return;
    reported.push_back(at);
    unit.error(at, nullptr, "implementation of `%.*s` is not general enough",
               unit.length_of(of->name), unit.text_of(of->name));
}

void PlaceholderCheck::run()
{
    const uint32_t count = table.regions.size();
    OwnedArray<uint32_t> placeholders;
    for (uint32_t i = 0; i < count; i++)
        if (table.regions[i].kind == Region::Kind::Placeholder)
            placeholders.push_back(i);
    if (placeholders.empty())
        return;
    longer.resize(count);
    shorter.resize(count);
    by.resize(count);
    for (uint32_t i = 0; i < count; i++)
        longer[i] = shorter[i] = by[i] = none;
    const uint32_t constraints = table.constraints.size();
    for (uint32_t i = table.first_constraint; i < constraints; i++)
        add(i - table.first_constraint);
    for (const uint32_t placeholder : placeholders) {
        const uint32_t from = raise(placeholder);
        if (from != none)
            report(placeholder, beside(placeholder, from, true));
        close();
    }
    for (const uint32_t placeholder : placeholders) {
        if (table.regions[placeholder].kind != Region::Kind::Placeholder)
            continue;
        const uint32_t to = follow(placeholder);
        if (to != none)
            report(placeholder, beside(placeholder, to, false));
        close();
    }
}

} // namespace

void check_placeholders(Unit &unit, RegionTable &regions)
{
    PlaceholderCheck(unit, regions).run();
}

} // namespace rust

} // extern "C++"
