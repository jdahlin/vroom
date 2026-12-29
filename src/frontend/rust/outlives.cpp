/*
 * outlives.cpp: a function's body asks no more of the lifetimes of its signature
 * than the signature says (Rust's RFC 2094, "Checking the lifetime bounds").
 *
 * Each lifetime 'a of the signature is a region of the body's RegionTable.  If
 * the constraints lead from 'a to another one, 'b, a value of the first is used
 * where one of the second has to be, and that asks for 'a: 'b: it is declared,
 * or follows from the types of the signature, as in `&'b &'a u8`.  One error is
 * reported for each 'a, at the constraint on the way that says the most.
 */
module;

#include <initializer_list>
#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

class OutlivesCheck
{
  public:
    OutlivesCheck(Program &of, RegionTable &regions, const FlowBody &whose)
        : program(of), unit(of.unit), table(regions), body(whose)
    {
    }
    void run();
    /* a closure's, whose own lifetimes are those that a call of it chooses.
       what the others are asked is left to the body around it */
    void run_closure();
    /* the constraints, each by itself: an item has nothing to be found */
    void run_item();
    void run_declared();

  private:
    /* what `from` leads to, and by which constraint */
    void follow(uint32_t from);
    bool is_known(uint32_t longer, uint32_t shorter) const;
    /* T: 'a, and that 'a does not outlive `to` is an error of its own */
    bool is_reported(uint32_t parameter, uint32_t to);
    bool is_declared(uint32_t longer, uint32_t shorter) const;
    /* the types of the signature are well-formed */
    void imply();
    const RegionConstraint &blamed(uint32_t from, uint32_t to) const;
    void report(uint32_t from, uint32_t to);
    void report_closure(uint32_t from, uint32_t to);
    void require_all_above(uint32_t own);
    /* one from outside that `own` outlives; 0: none */
    uint32_t outer_below(uint32_t own) const;
    /* E0309 to E0311 */
    void report_parameter(uint32_t from, uint32_t to, Location at);
    /* E0621: a parameter's type could name the other lifetime */
    bool report_unnamed(uint32_t unnamed, uint32_t named, Location at);

    Program &program;
    Unit &unit;
    RegionTable &table;
    const FlowBody &body;
    bool is_implied = false;
    OwnedArray<uint32_t> by; /* constraint + 1 */
    OwnedArray<uint32_t> open;
};

void OutlivesCheck::follow(uint32_t from)
{
    by.resize(table.regions.size());
    for (uint32_t &one : by)
        one = 0;
    open.clear();
    open.push_back(from);
    uint32_t next = 0;
    while (next < open.size()) {
        const auto at = open[next++];
        for (uint32_t n = table.first_constraint; n < table.constraints.size();
             n++) {
            const RegionConstraint &c = table.constraints[n];
            if (c.longer != at || by[c.shorter] || c.shorter == from)
                continue;
            by[c.shorter] = n + 1;
            open.push_back(c.shorter);
        }
    }
}

bool OutlivesCheck::is_known(uint32_t longer, uint32_t shorter) const
{
    if (is_declared(longer, shorter))
        return true;
    /* (<T as A>::B: its parts outlive it) */
    const Type *t = table.regions[longer].type;
    if (!t || !t->parameter->from)
        return false;
    for (Type *part : t->parameter->from.arguments) {
        const RegionType of = table.fresh(part);
        for (const uint32_t region : of.regions)
            if (!is_known(region, shorter))
                return false;
    }
    return true;
}

bool OutlivesCheck::is_reported(uint32_t parameter, uint32_t to)
{
    for (uint32_t i = static_region + 1; i < table.regions.size(); i++) {
        if (table.regions[i].kind != Region::Kind::Named ||
            !is_known(parameter, i))
            continue;
        follow(i);
        if (by[to])
            return true;
    }
    follow(parameter);
    return false;
}

bool OutlivesCheck::is_declared(uint32_t longer, uint32_t shorter) const
{
    OwnedArray<uint32_t> reached;
    reached.push_back(longer);
    for (uint32_t i = 0; i < reached.size(); i++) {
        if (reached[i] == shorter || reached[i] == static_region)
            return true;
        for (const RegionConstraint &c : table.known) {
            bool is_new = c.longer == reached[i];
            for (const uint32_t one : reached)
                is_new = is_new && one != c.shorter;
            if (is_new)
                reached.push_back(c.shorter);
        }
    }
    return false;
}

void OutlivesCheck::imply()
{
    is_implied = true;
    for (const RegionType &t : table.signed_types)
        table.imply(t);
}

/* how much a constraint says, the least the most.  (what is not written says
   nothing) */
static uint32_t interest(Cause cause)
{
    switch (cause) {
    case Cause::Return:
    case Cause::Opaque:
        return 0;
    case Cause::Argument:
    case Cause::Assignment:
    case Cause::Usage:
        return 1;
    case Cause::Other:
        break;
    }
    return 2;
}

const RegionConstraint &OutlivesCheck::blamed(uint32_t from, uint32_t to) const
{
    const RegionConstraint *found = nullptr;
    for (uint32_t at = to; at != from;) {
        const RegionConstraint &c = table.constraints[by[at] - 1];
        if (!found || interest(c.cause) < interest(found->cause))
            found = &c;
        at = c.longer;
    }
    return *found;
}

bool OutlivesCheck::report_unnamed(uint32_t unnamed, uint32_t named,
                                   Location at)
{
    const Region &of = table.regions[unnamed];
    if (of.kind != Region::Kind::Named || of.name ||
        !table.regions[named].name || !of.parameter || of.is_in_result)
        return false;
    const Function &f = *body.function;
    if ((f.has_self && of.parameter == 1) || (f.impl && f.impl->trait))
        return false;
    const Pattern &p = *f.parameters[of.parameter - 1].pattern;
    if (p.kind == Pattern::Kind::Binding && !p.element)
        unit.error(at, "E0621",
                   "explicit lifetime required in the type of `%.*s`",
                   unit.length_of(p.name), unit.text_of(p.name));
    else
        unit.error(at, "E0621", "explicit lifetime required in parameter type");
    return true;
}

void OutlivesCheck::report_parameter(uint32_t from, uint32_t to, Location at)
{
    const char *code = "E0311", *what = "parameter";
    if (to == static_region)
        code = "E0310";
    else if (table.regions[to].name)
        code = "E0309";
    Type *t = table.regions[from].type;
    if (t->parameter->from)
        what = "associated";
    unit.error(at, code, "the %s type `%s` may not live long enough", what,
               Spelled(program.types, t).c_str());
}

void OutlivesCheck::report(uint32_t from, uint32_t to)
{
    const RegionConstraint &c = blamed(from, to);
    if (table.regions[from].type) {
        report_parameter(from, to, c.at);
        return;
    }
    if (table.regions[to].kind == Region::Kind::Result) {
        unit.error(c.at, "E0700",
                   "hidden type captures lifetime that does not appear in "
                   "bounds");
        return;
    }
    if (report_unnamed(from, to, c.at) || report_unnamed(to, from, c.at))
        return;
    if (c.cause == Cause::Argument && to == static_region &&
        table.regions[from].parameter) {
        unit.error(c.at, "E0521", "borrowed data escapes outside of function");
        return;
    }
    unit.error(c.at, nullptr, "lifetime may not live long enough");
}

void OutlivesCheck::run()
{
    for (const Location at : table.not_general)
        unit.error(at, nullptr, "lifetime may not live long enough");
    const uint32_t count = table.regions.size();
    for (uint32_t from = static_region + 1; from < count; from++) {
        const bool is_parameter = table.regions[from].type != nullptr;
        if (table.regions[from].kind != Region::Kind::Named && !is_parameter)
            continue;
        follow(from);
        uint32_t to = 0;
        for (uint32_t i = static_region; i < count && !to; i++) {
            const Region::Kind kind = table.regions[i].kind;
            if (!by[i] || kind == Region::Kind::Found ||
                kind == Region::Kind::Parameter ||
                kind == Region::Kind::Placeholder ||
                (is_parameter && kind == Region::Kind::Result) ||
                is_known(from, i))
                continue;
            if (!is_implied)
                imply();
            if (!is_known(from, i))
                to = i;
        }
        if (to && !(is_parameter && is_reported(from, to)))
            report(from, to);
    }
}

uint32_t OutlivesCheck::outer_below(uint32_t own) const
{
    for (const RegionConstraint &c : table.known)
        if (c.shorter < table.first_region && c.shorter != static_region &&
            is_declared(own, c.shorter))
            return c.shorter;
    return 0;
}

void OutlivesCheck::report_closure(uint32_t from, uint32_t to)
{
    const RegionConstraint &c = blamed(from, to);
    if (c.cause == Cause::Return && from == table.called_with &&
        body.closure->use == Use::Write) {
        unit.error(c.at, nullptr,
                   "captured variable cannot escape `FnMut` closure body");
        return;
    }
    if ((c.cause == Cause::Argument || c.cause == Cause::Assignment) &&
        to < table.first_region) {
        unit.error(c.at, "E0521", "borrowed data escapes outside of closure");
        return;
    }
    unit.error(c.at, nullptr, "lifetime may not live long enough");
}

/* what goes into one of a closure's own, which is all that is known of it: it
   has to outlive each that is known to be above `own` */
void OutlivesCheck::require_all_above(uint32_t own)
{
    OwnedArray<uint32_t> above;
    for (const RegionConstraint &c : table.known)
        if (c.shorter == own && c.longer < table.first_region &&
            c.longer != static_region)
            above.push_back(c.longer);
    if (above.empty())
        above.push_back(static_region);
    const uint32_t count = table.regions.size();
    OwnedArray<bool> leads;
    leads.resize(count);
    for (bool &one : leads)
        one = false;
    open.clear();
    open.push_back(own);
    uint32_t next = 0;
    while (next < open.size()) {
        const auto at = open[next++];
        for (uint32_t n = table.first_constraint; n < table.constraints.size();
             n++) {
            const RegionConstraint &c = table.constraints[n];
            if (c.shorter != at || leads[c.longer] || c.longer == own)
                continue;
            leads[c.longer] = true;
            open.push_back(c.longer);
        }
    }
    for (uint32_t from = static_region + 1; from < table.first_region; from++) {
        if (!leads[from] || is_declared(from, own))
            continue;
        /* (what it leads to has been asked) */
        follow(from);
        bool is_done = false;
        for (uint32_t i = static_region + 1; i < table.first_region; i++)
            is_done = is_done || (by[i] && leads[i] && is_declared(i, own));
        const RegionConstraint c = blamed(from, own);
        for (uint32_t n = 0; !is_done && n < above.size(); n++)
            table.outlives(from, above[n], c.at, c.cause);
    }
}

void OutlivesCheck::run_closure()
{
    const uint32_t first = table.first_region, count = table.regions.size();
    for (uint32_t from = first; from < count; from++) {
        if (table.regions[from].kind != Region::Kind::Named)
            continue;
        follow(from);
        for (uint32_t to = static_region; to < count; to++) {
            if (!by[to] || !table.is_outer(to) ||
                table.regions[to].kind == Region::Kind::Parameter ||
                table.regions[to].kind == Region::Kind::Placeholder ||
                is_declared(from, to))
                continue;
            const uint32_t below = outer_below(from);
            if (!below) {
                report_closure(from, to);
                break;
            }
            const RegionConstraint c = blamed(from, to);
            table.outlives(below, to, c.at, c.cause);
        }
    }
    for (uint32_t own = first; own < count; own++)
        if (table.regions[own].kind == Region::Kind::Named)
            require_all_above(own);
    for (uint32_t own = first; own < count; own++)
        if (table.regions[own].kind == Region::Kind::Named)
            table.regions[own].kind = Region::Kind::Found;
}

void OutlivesCheck::run_item()
{
    for (const RegionConstraint &c : table.constraints) {
        const Region::Kind to = table.regions[c.shorter].kind;
        if (!c.at.at || is_known(c.longer, c.shorter) ||
            (to != Region::Kind::Named && to != Region::Kind::Static))
            continue;
        const Region &longer = table.regions[c.longer];
        if (longer.type)
            report_parameter(c.longer, c.shorter, c.at);
        else if (longer.kind != Region::Kind::Named)
            continue;
        else if (c.cause == Cause::Assignment)
            unit.error(c.at, "E0491",
                       "a reference has a longer lifetime than the data it "
                       "references");
        else if (c.cause == Cause::Argument)
            unit.error(c.at, "E0477",
                       "the type does not fulfill the required lifetime");
        else
            unit.error(c.at, "E0478", "lifetime bound not satisfied");
    }
}

/* reference.items.impl.trait: no bound that the trait's item has not */
void OutlivesCheck::run_declared()
{
    for (const RegionConstraint &c : table.constraints)
        if (!is_known(c.longer, c.shorter))
            unit.error(c.at, "E0276",
                       "impl has stricter requirements than trait");
}

} // namespace

void check_formed(Program &program, const Adt &a, const Environment &in)
{
    RegionTable table(program);
    table.is_item = true;
    RegionScope own{.in = in};
    table.body = &own;
    table.open(own, a.generics);
    own.self = table.fresh(in.self);
    OwnedArray<RegionType> fields;
    program.unit.quiet++;
    for (const Variant &v : a.variants)
        for (const FieldSyntax &f : v.fields)
            fields.push_back(
                table.convert(*f.type, program.convert(*f.type, in), own));
    /* (reference.trait-bounds: a field's `&'a T` says T: 'a, but no field says
       T: 'static) */
    const uint32_t declared = table.known.size();
    for (const RegionType &field : fields)
        table.imply(field);
    for (uint32_t i = declared; i < table.known.size(); i++)
        if (table.known[i].shorter == static_region)
            table.known[i].shorter = table.known[i].longer;
    program.unit.quiet--;
    uint32_t next = 0;
    for (const Variant &v : a.variants)
        for (const FieldSyntax &f : v.fields)
            table.require_formed(fields[next++], f.type->at);
    OutlivesCheck(program, table, {}).run_item();
}

/* what i's header, whose names are `own`, gives to the trait */
static RegionScope trait_scope(Program &program, RegionTable &table,
                               const Impl &i, const RegionScope &own)
{
    const Environment &in = own.in;
    RegionScope of{.in = {.outer = i.trait->generics,
                          .self = in.self,
                          .trait = in.trait,
                          .module = i.trait->module},
                   .self = own.self};
    OwnedArray<RegionName> names;
    OwnedArray<RegionType> arguments;
    const PathSegment &last = i.trait_path->last();
    const List<LifetimeParameter> &lifetimes = i.trait->generics.lifetimes;
    for (uint32_t n = 0; n < lifetimes.count; n++) {
        RegionName one{.name = lifetimes[n].name,
                       .region = table.fresh(Region::Kind::Named)};
        for (const RegionName &named : own.names)
            if (n < last.lifetimes.count &&
                last.lifetimes[n].name == named.name)
                one.region = named.region;
        if (n < last.lifetimes.count &&
            program.unit.is_named(last.lifetimes[n].name, "static"))
            one.region = static_region;
        names.push_back(one);
    }
    for (uint32_t n = 0; n < last.arguments.count; n++) {
        if (n + 1 >= in.trait.arguments.count)
            break;
        arguments.push_back(
            table.convert(*last.arguments[n], in.trait.arguments[n + 1], own));
        table.imply(arguments.back());
    }
    of.names = program.unit.pool.list(names);
    of.arguments = program.unit.pool.list(arguments);
    return of;
}

void check_formed(Program &program, const Impl &i, const Environment &in)
{
    RegionTable table(program);
    table.is_item = true;
    RegionScope own{.in = in};
    table.body = &own;
    table.open(own, i.generics);
    program.unit.quiet++;
    own.self = table.convert(*i.self_type, in.self, own);
    table.imply(own.self);
    const RegionScope of = trait_scope(program, table, i, own);
    const List<RegionName> &names = of.names;
    program.unit.quiet--;
    table.require_bounds(own.self, i.trait->outlives, of, i.self_type->at);
    for (const Alias *a : i.types) {
        if (!a->type || !a->generics.empty())
            continue;
        program.unit.quiet++;
        RegionScope inner = own;
        table.open_type(inner, *a);
        const RegionType t =
            table.convert(*a->type, program.convert(*a->type, in), inner);
        program.unit.quiet--;
        table.require_formed(t, a->type->at);
        for (const Alias *declared : i.trait->types) {
            const uint32_t count = a->generics.lifetimes.count;
            if (declared->name != a->name ||
                declared->generics.lifetimes.count != count)
                continue;
            OwnedArray<RegionName> all;
            for (const RegionName &one : names)
                all.push_back(one);
            for (uint32_t n = 0; n < count; n++)
                all.push_back(
                    {.name = declared->generics.lifetimes[n].name,
                     .region = inner.names[own.names.count + n].region});
            RegionScope there = of;
            there.names = {.items = all.data(), .count = all.size()};
            table.require_bounds(t, declared->outlives, there, a->type->at);
        }
    }
    OutlivesCheck(program, table, {}).run_item();
}

void check_not_stricter(Program &program, const Impl &i, const Environment &in,
                        const Generics &declared, const Function *f)
{
    const Generics &all = in.inner;
    const uint32_t lifetimes = all.lifetimes.count;
    if (lifetimes != declared.lifetimes.count)
        return;
    RegionTable table(program);
    table.is_item = true;
    RegionScope own{.in = in};
    table.body = &own;
    OwnedArray<RegionName> names;
    for (const Generics *of : {&in.outer, &in.inner})
        for (const LifetimeParameter &p : of->lifetimes)
            names.push_back(
                {.name = p.name,
                 .region = table.fresh(Region::Kind::Named, p.name)});
    own.names = program.unit.pool.list(names);
    OwnedArray<RegionType> arguments;
    for (Type *argument : in.arguments)
        arguments.push_back(table.fresh(argument));
    own.arguments = program.unit.pool.list(arguments);
    program.unit.quiet++;
    own.self = table.convert(*i.self_type, in.self, own);
    table.imply(own.self);
    table.know(i.generics, own);
    RegionScope there = trait_scope(program, table, i, own);
    names.clear();
    for (const RegionName &one : there.names)
        names.push_back(one);
    for (uint32_t n = 0; n < lifetimes; n++)
        names.push_back(
            {.name = declared.lifetimes[n].name,
             .region = own.names[i.generics.lifetimes.count + n].region});
    arguments.clear();
    for (const RegionType &one : there.arguments)
        arguments.push_back(one);
    for (uint32_t n = i.generics.count; n < own.arguments.count; n++)
        arguments.push_back(own.arguments[n]);
    there.names = program.unit.pool.list(names);
    there.arguments = program.unit.pool.list(arguments);
    there.in.inner = declared;
    there.in.arguments = program.joined(
        {.items = in.trait.arguments.items + 1,
         .count = in.trait.arguments.count - 1},
        {.items = in.arguments.items + i.generics.count, .count = all.count});
    table.know(declared, there);
    /* (what the signature says is known too) */
    for (uint32_t n = 0; f && n < f->parameters.count; n++) {
        const TypeSyntax &t = *f->parameters[n].type;
        table.imply(table.convert(t, program.convert(t, in), own));
    }
    table.constraints.clear();
    table.require_known(all, own);
    program.unit.quiet--;
    OutlivesCheck(program, table, {}).run_declared();
}

void check_outlives(Program &program, RegionTable &regions,
                    const FlowBody &body)
{
    if (body.function)
        OutlivesCheck(program, regions, body).run();
    else if (body.closure)
        OutlivesCheck(program, regions, body).run_closure();
}

} // namespace rust

} // extern "C++"
