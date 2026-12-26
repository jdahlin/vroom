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
#include "flow.h"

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

  private:
    /* what `from` leads to, and by which constraint */
    void follow(uint32_t from);
    bool is_known(uint32_t longer, uint32_t shorter) const;
    bool is_declared(uint32_t longer, uint32_t shorter) const;
    /* the types of the signature are well-formed */
    void imply();
    const RegionConstraint &blamed(uint32_t from, uint32_t to) const;
    void report(uint32_t from, uint32_t to);
    void report_closure(uint32_t from, uint32_t to);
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
    open.resize(0);
    open.append(from);
    for (uint32_t i = 0; i < open.size(); i++)
        for (uint32_t n = table.first_constraint; n < table.constraints.size();
             n++) {
            const RegionConstraint &c = table.constraints[n];
            if (c.longer != open[i] || by[c.shorter] || c.shorter == from)
                continue;
            by[c.shorter] = n + 1;
            open.append(c.shorter);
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

bool OutlivesCheck::is_declared(uint32_t longer, uint32_t shorter) const
{
    OwnedArray<uint32_t> reached;
    reached.append(longer);
    for (uint32_t i = 0; i < reached.size(); i++) {
        if (reached[i] == shorter || reached[i] == static_region)
            return true;
        for (const RegionConstraint &c : table.known) {
            bool is_new = c.longer == reached[i];
            for (const uint32_t one : reached)
                is_new = is_new && one != c.shorter;
            if (is_new)
                reached.append(c.shorter);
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
    for (const NotGeneral &one : table.not_general)
        if (!one.of)
            unit.error(one.at, nullptr, "lifetime may not live long enough");
        else
            unit.error(one.at, nullptr,
                       "implementation of `%.*s` is not general enough",
                       unit.length_of(one.of->name),
                       unit.text_of(one.of->name));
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
                (is_parameter && kind == Region::Kind::Result) ||
                is_known(from, i))
                continue;
            if (!is_implied)
                imply();
            if (!is_known(from, i))
                to = i;
        }
        if (to)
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
    /* what goes into one of its own has to outlive each it may be */
    for (uint32_t own = first; own < count; own++) {
        if (table.regions[own].kind != Region::Kind::Named)
            continue;
        const Location at = body.closure->expression->at;
        bool is_below = false;
        for (uint32_t i = 0; i < table.known.size(); i++) {
            const RegionConstraint c = table.known[i];
            if (c.shorter != own || c.longer >= first ||
                c.longer == static_region)
                continue;
            table.outlives(own, c.longer, at, Cause::Other);
            is_below = true;
        }
        if (!is_below)
            table.outlives(own, static_region, at, Cause::Other);
    }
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
            fields.append(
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
    /* what the header gives to the trait */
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
        names.append(one);
    }
    for (uint32_t n = 0; n < last.arguments.count; n++) {
        if (n + 1 >= in.trait.arguments.count)
            break;
        arguments.append(
            table.convert(*last.arguments[n], in.trait.arguments[n + 1], own));
        table.imply(arguments.back());
    }
    of.names = {.items = names.data(), .count = names.size()};
    of.arguments = {.items = arguments.data(), .count = arguments.size()};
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
                all.append(one);
            for (uint32_t n = 0; n < count; n++)
                all.append({.name = declared->generics.lifetimes[n].name,
                            .region = inner.names[own.names.count + n].region});
            RegionScope there = of;
            there.names = {.items = all.data(), .count = all.size()};
            table.require_bounds(t, declared->outlives, there, a->type->at);
        }
    }
    OutlivesCheck(program, table, {}).run_item();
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
