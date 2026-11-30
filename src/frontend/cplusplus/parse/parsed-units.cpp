/*
 * parsed-units.cpp: parsed chunks of header units (parsed-units.h): the
 * declared_names calls noted while a chunk is recorded, the recording at
 * the translation unit's top level, and the replay.
 */
#include "parsed-units.h"

#include <stdio.h>
#include <stdlib.h>

#include "../cplusplus-internal.h"

namespace cplusplus
{

/* ---- the log --------------------------------------------------------- */

uint32_t names_log::name_ref(uint32_t name)
{
    if (!name)
        return 0;
    uint32_t id = name - 1;
    if (local_of.size() <= id) {
        size_t old = local_of.size();
        local_of.resize(id + 1);
        memset(local_of.data() + old, 0, (id + 1 - old) * sizeof(uint32_t));
    }
    if (!local_of[id]) {
        size_t n;
        const char *s = pp->identifier_spelling(id, &n);
        chunk_string c{static_cast<uint32_t>(strings.size()),
                       static_cast<uint32_t>(n)};
        vbuffer_append(strings.get(), s, n);
        spellings.append(c);
        local_of[id] = static_cast<uint32_t>(spellings.size());
    }
    return local_of[id];
}

uint32_t names_log::scope_ref(scope_index s)
{
    if (!s.index())
        return 0;
    if (s.index() < value_of.size() && value_of[s.index()])
        return value_of[s.index()];
    /* a scope no call of the chunk gave: the chunk depends on state it
       cannot name */
    valid = false;
    return 0;
}

void names_log::produce(scope_index s)
{
    values++;
    if (!s.index())
        return;
    if (value_of.size() <= s.index()) {
        size_t old = value_of.size();
        value_of.resize(s.index() + 1);
        memset(value_of.data() + old, 0,
               (s.index() + 1 - old) * sizeof(uint32_t));
    }
    value_of[s.index()] = values;
}

namespace
{

names_entry &note(names_log &log, names_op op, unsigned complete_contexts)
{
    names_entry e;
    e.op = op;
    e.complete_contexts = complete_contexts;
    log.entries.append(e);
    return log.entries.back();
}

} // namespace

/* ---- declared_names: the public methods, noting their calls --------- */

/* a call is noted only at the outermost level: the methods call each other */
struct names_call {
    declared_names &n;
    bool outer;
    explicit names_call(declared_names &names)
        : n(names), outer(names.log && names.log_depth == 0)
    {
        n.log_depth++;
    }
    ~names_call()
    {
        n.log_depth--;
    }
    names_call(const names_call &) = delete;
    names_call &operator=(const names_call &) = delete;
};

scope_index declared_names::enter_namespace(uint32_t name, bool inline_)
{
    names_call c(*this);
    scope_index r = enter_namespace_impl(name, inline_);
    if (c.outer) {
        names_entry &e =
            note(*log, names_op::enter_namespace, complete_contexts);
        e.name = log->name_ref(name);
        e.small = inline_;
        log->produce(r);
    }
    return r;
}

scope_index declared_names::enter(scope_kind kind)
{
    names_call c(*this);
    scope_index r = enter_impl(kind);
    if (c.outer) {
        note(*log, names_op::enter, complete_contexts).small =
            static_cast<uint8_t>(kind);
        log->produce(r);
    }
    return r;
}

void declared_names::reenter(scope_index region)
{
    names_call c(*this);
    if (c.outer)
        note(*log, names_op::reenter, complete_contexts).a =
            log->scope_ref(region);
    reenter_impl(region);
}

void declared_names::leave()
{
    names_call c(*this);
    if (c.outer)
        note(*log, names_op::leave, complete_contexts);
    leave_impl();
}

void declared_names::note_current() const
{
    if (log_depth)
        return;
    note(*log, names_op::current, complete_contexts);
    log->produce(current_scope);
}

void declared_names::declare(uint32_t name, name_kind kind, scope_index region,
                             bool dependent)
{
    names_call c(*this);
    if (c.outer) {
        names_entry &e = note(*log, names_op::declare, complete_contexts);
        e.name = log->name_ref(name);
        e.small = static_cast<uint8_t>(kind);
        e.a = log->scope_ref(region);
        e.flag = dependent;
    }
    declare_impl(name, kind, region, dependent);
}

void declared_names::declare_in(scope_index in, uint32_t name, name_kind kind,
                                scope_index region, bool dependent)
{
    names_call c(*this);
    if (c.outer) {
        names_entry &e = note(*log, names_op::declare_in, complete_contexts);
        e.a = log->scope_ref(in);
        e.name = log->name_ref(name);
        e.small = static_cast<uint8_t>(kind);
        e.b = log->scope_ref(region);
        e.flag = dependent;
    }
    declare_in_impl(in, name, kind, region, dependent);
}

void declared_names::declare_template_parameter(uint32_t name, name_kind kind)
{
    names_call c(*this);
    if (c.outer) {
        names_entry &e =
            note(*log, names_op::declare_template_parameter, complete_contexts);
        e.name = log->name_ref(name);
        e.small = static_cast<uint8_t>(kind);
    }
    declare_template_parameter_impl(name, kind);
}

scope_index declared_names::declaring_scope() const
{
    names_call c(*const_cast<declared_names *>(this));
    scope_index r = declaring_scope_impl();
    if (c.outer) {
        note(*log, names_op::declaring_scope, complete_contexts);
        log->produce(r);
    }
    return r;
}

bool declared_names::declares_here(uint32_t name) const
{
    names_call c(*const_cast<declared_names *>(this));
    bool concrete = false;
    bool r = find(declaring_scope(), name, 0, concrete) != nullptr;
    if (c.outer) {
        names_entry &e = note(*log, names_op::declares_here, complete_contexts);
        e.name = log->name_ref(name);
        e.result = r;
    }
    return r;
}

#define NAMES_BOOL_QUERY(method, op)                                           \
    bool declared_names::method(uint32_t name) const                           \
    {                                                                          \
        names_call c(*const_cast<declared_names *>(this));                     \
        bool r = method##_impl(name);                                          \
        if (c.outer) {                                                         \
            names_entry &e = note(*log, names_op::op, complete_contexts);      \
            e.name = log->name_ref(name);                                      \
            e.result = r;                                                      \
        }                                                                      \
        return r;                                                              \
    }
NAMES_BOOL_QUERY(declared_as_member_template, declared_as_member_template)
NAMES_BOOL_QUERY(declared_as_member_variable_template,
                 declared_as_member_variable_template)
NAMES_BOOL_QUERY(declared_only_as_member_type_template,
                 declared_only_as_member_type_template)
#undef NAMES_BOOL_QUERY

void declared_names::assume_member_template(uint32_t name, bool variable)
{
    names_call c(*this);
    if (c.outer) {
        names_entry &e =
            note(*log, names_op::assume_member_template, complete_contexts);
        e.name = log->name_ref(name);
        e.small = variable;
    }
    assume_member_template_impl(name, variable);
}

bool declared_names::encloses_current(scope_index region) const
{
    names_call c(*const_cast<declared_names *>(this));
    bool r = encloses_current_impl(region);
    if (c.outer) {
        names_entry &e =
            note(*log, names_op::encloses_current, complete_contexts);
        e.a = log->scope_ref(region);
        e.result = r;
    }
    return r;
}

scope_index declared_names::nearest_namespace_or_block() const
{
    names_call c(*const_cast<declared_names *>(this));
    scope_index r = nearest_namespace_or_block_impl();
    if (c.outer) {
        note(*log, names_op::nearest_namespace_or_block, complete_contexts);
        log->produce(r);
    }
    return r;
}

bool declared_names::within_template() const
{
    names_call c(*const_cast<declared_names *>(this));
    bool r = within_template_impl();
    if (c.outer)
        note(*log, names_op::within_template, complete_contexts).result = r;
    return r;
}

bool declared_names::within_class_template_member() const
{
    names_call c(*const_cast<declared_names *>(this));
    bool r = within_class_template_member_impl();
    if (c.outer)
        note(*log, names_op::within_class_template_member, complete_contexts)
            .result = r;
    return r;
}

void declared_names::note_kind_of(scope_index region) const
{
    if (log_depth)
        return;
    names_entry &e = note(*log, names_op::kind_of, complete_contexts);
    e.a = log->scope_ref(region);
    e.result = static_cast<uint32_t>(scopes[region].kind);
}

void declared_names::add_base(scope_index derived, scope_index base,
                              bool concrete)
{
    names_call c(*this);
    if (c.outer) {
        names_entry &e = note(*log, names_op::add_base, complete_contexts);
        e.a = log->scope_ref(derived);
        e.b = log->scope_ref(base);
        e.small = concrete;
    }
    add_base_impl(derived, base, concrete);
}

void declared_names::set_dependent_base(scope_index region)
{
    if (log && !log_depth)
        note(*log, names_op::set_dependent_base, complete_contexts).a =
            log->scope_ref(region);
    scopes[region].dependent_base = true;
}

bool declared_names::has_dependent_base(scope_index region) const
{
    bool r = scopes[region].dependent_base;
    if (log && !log_depth) {
        names_entry &e =
            note(*log, names_op::has_dependent_base, complete_contexts);
        e.a = log->scope_ref(region);
        e.result = r;
    }
    return r;
}

scope_index declared_names::snapshot(scope_index region)
{
    names_call c(*this);
    uint32_t a = 0;
    if (c.outer)
        a = log->scope_ref(region);
    scope_index r = snapshot_impl(region);
    if (c.outer) {
        note(*log, names_op::snapshot, complete_contexts).a = a;
        log->produce(r);
    }
    return r;
}

void declared_names::set_complete(scope_index region, scope_index complete)
{
    names_call c(*this);
    if (c.outer) {
        names_entry &e = note(*log, names_op::set_complete, complete_contexts);
        e.a = log->scope_ref(region);
        e.b = log->scope_ref(complete);
    }
    set_complete_impl(region, complete);
}

void declared_names::define_class(scope_index in, uint32_t name,
                                  scope_index region)
{
    names_call c(*this);
    if (c.outer) {
        names_entry &e = note(*log, names_op::define_class, complete_contexts);
        e.a = log->scope_ref(in);
        e.name = log->name_ref(name);
        e.b = log->scope_ref(region);
    }
    define_class_impl(in, name, region);
}

void declared_names::declare_namespace_alias(uint32_t name,
                                             scope_index nominated)
{
    names_call c(*this);
    if (c.outer) {
        names_entry &e =
            note(*log, names_op::declare_namespace_alias, complete_contexts);
        e.name = log->name_ref(name);
        e.a = log->scope_ref(nominated);
    }
    declare_namespace_alias_impl(name, nominated);
}

void declared_names::use_namespace(scope_index nominated)
{
    names_call c(*this);
    if (c.outer)
        note(*log, names_op::use_namespace, complete_contexts).a =
            log->scope_ref(nominated);
    use_namespace_impl(nominated);
}

void declared_names::note_journal_mark() const
{
    if (log_depth)
        return;
    names_entry &e = note(*log, names_op::journal_mark, complete_contexts);
    e.journal = static_cast<uint32_t>(journal.size() - log->journal_at_start);
    log->produce(current_scope);
}

void declared_names::rollback(mark m)
{
    names_call c(*this);
    if (c.outer) {
        if (m.journal < log->journal_at_start)
            log->valid = false;
        names_entry &e = note(*log, names_op::rollback, complete_contexts);
        e.journal = static_cast<uint32_t>(m.journal - log->journal_at_start);
        e.a = log->scope_ref(m.current);
    }
    rollback_impl(m);
}

void declared_names::push_template_parameters(scope_index region)
{
    if (log && !log_depth)
        note(*log, names_op::push_template_parameters, complete_contexts).a =
            log->scope_ref(region);
    template_parameters_in_effect.append(region);
}

void declared_names::pop_template_parameters()
{
    if (log && !log_depth)
        note(*log, names_op::pop_template_parameters, complete_contexts);
    template_parameters_in_effect.resize(template_parameters_in_effect.size() -
                                         1);
}

/* a lookup: its answer, and its out scope and dependence when asked */
#define NAMES_LOOKUP(method, op, has_in)                                       \
    name_kind declared_names::method(                                          \
        NAMES_LOOKUP_PARAMS_##has_in uint32_t name,                            \
        optional<scope_index &> scope, optional<bool &> dependent)             \
    {                                                                          \
        names_call c(*this);                                                   \
        uint32_t a = 0;                                                        \
        if (c.outer)                                                           \
            a = NAMES_LOOKUP_REF_##has_in;                                     \
        name_kind r =                                                          \
            method##_impl(NAMES_LOOKUP_ARGS_##has_in name, scope, dependent);  \
        if (c.outer) {                                                         \
            names_entry &e = note(*log, names_op::op, complete_contexts);      \
            e.a = a;                                                           \
            e.name = log->name_ref(name);                                      \
            e.result = static_cast<uint32_t>(r);                               \
            if (scope) {                                                       \
                e.outs |= 1;                                                   \
                log->produce(scope.value());                                   \
            }                                                                  \
            if (dependent) {                                                   \
                e.outs |= 2;                                                   \
                e.out_dependent = dependent.value();                           \
            }                                                                  \
        }                                                                      \
        return r;                                                              \
    }
#define NAMES_LOOKUP_PARAMS_0
#define NAMES_LOOKUP_PARAMS_1 scope_index in,
#define NAMES_LOOKUP_ARGS_0
#define NAMES_LOOKUP_ARGS_1 in,
#define NAMES_LOOKUP_REF_0 0
#define NAMES_LOOKUP_REF_1 log->scope_ref(in)
NAMES_LOOKUP(lookup_unqualified, lookup_unqualified, 0)
NAMES_LOOKUP(lookup_unqualified_nested, lookup_unqualified_nested, 0)
NAMES_LOOKUP(lookup_qualified_nested, lookup_qualified_nested, 1)
NAMES_LOOKUP(lookup_qualified, lookup_qualified, 1)
#undef NAMES_LOOKUP

name_kind declared_names::lookup_elaborated(uint32_t name)
{
    names_call c(*this);
    name_kind r = lookup_elaborated_impl(name);
    if (c.outer) {
        names_entry &e =
            note(*log, names_op::lookup_elaborated, complete_contexts);
        e.name = log->name_ref(name);
        e.result = static_cast<uint32_t>(r);
    }
    return r;
}

/* ---- replay of a log --------------------------------------------------- */

namespace
{

struct names_replay {
    declared_names &names;
    preprocessor &pp;
    const parsed_chunk &chunk;
    owned_array<scope_index> values;
    owned_array<uint32_t> ids; /* the chunk's names: identifier plus one */
    size_t journal_at_start;

    scope_index scope(uint32_t ref) const
    {
        if (!ref)
            return scope_index{};
        return values[ref - 1];
    }
    uint32_t name(uint32_t ref)
    {
        if (!ref)
            return 0;
        if (!ids[ref - 1]) {
            const chunk_string &s = chunk.spellings[ref - 1];
            ids[ref - 1] =
                pp.identifier(chunk.strings.data() + s.offset, s.length) + 1;
        }
        return ids[ref - 1];
    }
    void produce(scope_index s)
    {
        values.append(s);
    }

    /* the calls again; false at the first answer that differs */
    bool run()
    {
        for (const names_entry &e : chunk.log) {
            if (!step(e))
                return false;
        }
        return true;
    }
    bool step(const names_entry &e)
    {
        names.complete_contexts = e.complete_contexts;
        {
            switch (e.op) {
            case names_op::enter_namespace:
                produce(names.enter_namespace(name(e.name), e.small != 0));
                break;
            case names_op::enter:
                produce(names.enter(static_cast<scope_kind>(e.small)));
                break;
            case names_op::reenter:
                names.reenter(scope(e.a));
                break;
            case names_op::leave:
                names.leave();
                break;
            case names_op::current:
                produce(names.current());
                break;
            case names_op::declare:
                names.declare(name(e.name), static_cast<name_kind>(e.small),
                              scope(e.a), e.flag != 0);
                break;
            case names_op::declare_in:
                names.declare_in(scope(e.a), name(e.name),
                                 static_cast<name_kind>(e.small), scope(e.b),
                                 e.flag != 0);
                break;
            case names_op::declare_template_parameter:
                names.declare_template_parameter(
                    name(e.name), static_cast<name_kind>(e.small));
                break;
            case names_op::declaring_scope:
                produce(names.declaring_scope());
                break;
            case names_op::declares_here:
                if (names.declares_here(name(e.name)) != (e.result != 0))
                    return false;
                break;
            case names_op::declared_as_member_template:
                if (names.declared_as_member_template(name(e.name)) !=
                    (e.result != 0))
                    return false;
                break;
            case names_op::declared_as_member_variable_template:
                if (names.declared_as_member_variable_template(name(e.name)) !=
                    (e.result != 0))
                    return false;
                break;
            case names_op::declared_only_as_member_type_template:
                if (names.declared_only_as_member_type_template(name(e.name)) !=
                    (e.result != 0))
                    return false;
                break;
            case names_op::assume_member_template:
                names.assume_member_template(name(e.name), e.small != 0);
                break;
            case names_op::encloses_current:
                if (names.encloses_current(scope(e.a)) != (e.result != 0))
                    return false;
                break;
            case names_op::nearest_namespace_or_block:
                produce(names.nearest_namespace_or_block());
                break;
            case names_op::within_template:
                if (names.within_template() != (e.result != 0))
                    return false;
                break;
            case names_op::within_class_template_member:
                if (names.within_class_template_member() != (e.result != 0))
                    return false;
                break;
            case names_op::kind_of:
                if (static_cast<uint32_t>(names.kind_of(scope(e.a))) !=
                    e.result)
                    return false;
                break;
            case names_op::add_base:
                names.add_base(scope(e.a), scope(e.b), e.small != 0);
                break;
            case names_op::set_dependent_base:
                names.set_dependent_base(scope(e.a));
                break;
            case names_op::has_dependent_base:
                if (names.has_dependent_base(scope(e.a)) != (e.result != 0))
                    return false;
                break;
            case names_op::snapshot:
                produce(names.snapshot(scope(e.a)));
                break;
            case names_op::set_complete:
                names.set_complete(scope(e.a), scope(e.b));
                break;
            case names_op::define_class:
                names.define_class(scope(e.a), name(e.name), scope(e.b));
                break;
            case names_op::declare_namespace_alias:
                names.declare_namespace_alias(name(e.name), scope(e.a));
                break;
            case names_op::use_namespace:
                names.use_namespace(scope(e.a));
                break;
            case names_op::lookup_unqualified:
            case names_op::lookup_unqualified_nested:
            case names_op::lookup_qualified_nested:
            case names_op::lookup_qualified: {
                scope_index out{};
                bool dependent = false;
                optional<scope_index &> want_scope;
                optional<bool &> want_dependent;
                if (e.outs & 1)
                    want_scope = optional<scope_index &>(out);
                if (e.outs & 2)
                    want_dependent = optional<bool &>(dependent);
                name_kind k = name_kind{};
                if (e.op == names_op::lookup_unqualified)
                    k = names.lookup_unqualified(name(e.name), want_scope,
                                                 want_dependent);
                else if (e.op == names_op::lookup_unqualified_nested)
                    k = names.lookup_unqualified_nested(
                        name(e.name), want_scope, want_dependent);
                else if (e.op == names_op::lookup_qualified_nested)
                    k = names.lookup_qualified_nested(
                        scope(e.a), name(e.name), want_scope, want_dependent);
                else
                    k = names.lookup_qualified(scope(e.a), name(e.name),
                                               want_scope, want_dependent);
                if (static_cast<uint32_t>(k) != e.result)
                    return false;
                if ((e.outs & 2) && dependent != (e.out_dependent != 0))
                    return false;
                if (e.outs & 1)
                    produce(out);
                break;
            }
            case names_op::lookup_elaborated:
                if (static_cast<uint32_t>(
                        names.lookup_elaborated(name(e.name))) != e.result)
                    return false;
                break;
            case names_op::journal_mark: {
                declared_names::mark m = names.journal_mark();
                if (m.journal - journal_at_start != e.journal)
                    return false;
                produce(m.current);
                break;
            }
            case names_op::rollback:
                names.rollback({journal_at_start + e.journal, scope(e.a)});
                break;
            case names_op::push_template_parameters:
                names.push_template_parameters(scope(e.a));
                break;
            case names_op::pop_template_parameters:
                names.pop_template_parameters();
                break;
            }
        }
        return true;
    }
};

} // namespace

/* ---- the parser's side ------------------------------------------------ */

/* the parser sees a token's kind, its spelling and its line flags */
static uint64_t chunk_tokens_hash(token_stream &tokens, token_index first,
                                  uint32_t count)
{
    uint64_t h = 1469598103934665603ull;
    owned_buffer s;
    for (uint32_t i = 0; i < count; i++) {
        token_index t = token_index(first.index() + i);
        const token &k = tokens[t];
        unsigned char head[3] = {
            static_cast<unsigned char>(k.kind),
            static_cast<unsigned char>(k.preprocessing.at_start_of_line),
            static_cast<unsigned char>(k.preprocessing.after_white_space)};
        s.clear();
        tokens.spelling(t, s.get());
        for (unsigned char c : head) {
            h ^= c;
            h *= 1099511628211ull;
        }
        for (size_t j = 0; j < s.size(); j++) {
            h ^= static_cast<unsigned char>(s.data()[j]);
            h *= 1099511628211ull;
        }
        h ^= 0xff;
        h *= 1099511628211ull;
    }
    return h;
}

/* the parser at rest at the top level: nothing a declaration started is
   open (doc/PLAN-cxx-snapshot.md CS2's boundary) */
bool parser::chunk_at_rest() const
{
    return tokens.pp.options.header_units && !names.log &&
           names.current_scope_raw() == declared_names::global_namespace &&
           !names.template_parameters_in_effect.size() && !split_active &&
           !nesting_limit_exceeded && !speculation;
}

/* a declaration about to be parsed: replayed from a chunk of the unit
   whose own text the next token is in, if one's names still answer alike */
bool parser::chunk_replay()
{
    if (!chunk_at_rest())
        return false;
    token_index p = position;
    (void)tokens[p];
    if (p.index() >= tokens.made())
        return false;
    source_location loc = tokens.location(p);
    const source_files::entry *e = tokens.files.find(loc);
    if (!e || !e->unit || !e->unit_replayed)
        return false;
    owned_array<parsed_chunk *> candidates;
    unit_chunks_at(e->unit, loc - e->base, candidates);
    for (parsed_chunk *c : candidates) {
        token_index last =
            static_cast<token_index>(p.index() + c->token_count - 1);
        (void)tokens[last];
        if (last.index() >= tokens.made())
            continue;
        source_location l = tokens.location(last);
        if (tokens.files.find(l) != e || l - e->base != c->last_offset ||
            chunk_tokens_hash(tokens, p, c->token_count) != c->token_hash)
            continue;
        declared_names::mark m = names.journal_mark();
        names_replay r{names, tokens.pp, *c, {}, {}, m.journal};
        r.ids.resize(c->spellings.size());
        memset(r.ids.data(), 0, r.ids.size() * sizeof(uint32_t));
        unsigned contexts = names.complete_contexts;
        bool same = r.run();
        names.complete_contexts = contexts;
        if (!same ||
            names.current_scope_raw() != declared_names::global_namespace ||
            names.template_parameters_in_effect.size()) {
            names.rollback(m);
            while (names.template_parameters_in_effect.size())
                names.pop_template_parameters();
            unit_chunk_count(2, c->token_count);
            continue;
        }
        if (getenv("VCC_CHUNK_CHECK")) {
            names.rollback(m);
            while (names.template_parameters_in_effect.size())
                names.pop_template_parameters();
            chunk_expected = c;
            return false;
        }
        uint32_t node_shift = static_cast<uint32_t>(tree.size());
        uint32_t token_shift = p.index();
        tree.append_relocated(c->nodes.data(), c->nodes.size(),
                              c->children.data(), c->children.size(),
                              node_shift, token_shift);
        for (syntax_child child : c->pending)
            pending.append(relocated_child(child, node_shift, token_shift));
        for (uint32_t t : c->splits)
            tree.split_tokens.append(static_cast<token_index>(t + token_shift));
        for (uint32_t t : c->template_names)
            tree.template_names_as_types.append(
                static_cast<token_index>(t + token_shift));
        for (size_t i = 0; i + 1 < c->named_tokens.size(); i += 2)
            tokens.name_token(
                static_cast<token_index>(c->named_tokens[i] + token_shift),
                r.name(c->named_tokens[i + 1]));
        position = static_cast<token_index>(p.index() + c->token_count);
        chunk_count_replayed++;
        unit_chunk_count(1, c->token_count);
        return true;
    }
    return false;
}

/* one top-level declaration parsed: kept as a chunk of its header's unit
   if it is one */
void parser::chunk_declaration()
{
    if (!chunk_at_rest()) {
        declaration();
        return;
    }
    token_index p0 = position;
    size_t n0 = tree.size(), c0 = tree.child_size(), q0 = pending.size();
    size_t s0 = tree.split_tokens.size(),
           t0 = tree.template_names_as_types.size();
    size_t u0 = unparsed_reasons.size(), r0 = specialization_regions.size();
    size_t f0 = friend_names.size();
    size_t d0 = diagnostics.messages.size() + diagnostics.error_count +
                diagnostics.warning_count;
    names_log log;
    log.pp = &tokens.pp;
    log.journal_at_start = names.journal_size();
    names.log = &log;
    tokens.chunk_log = &log;
    declaration();
    names.log = nullptr;
    tokens.chunk_log = nullptr;
    token_index p1 = position;
    if (chunk_expected) {
        chunk_check(log, n0, c0, p0, p1);
        chunk_expected = nullptr;
    }
    const char *why = nullptr;
    if (!log.valid)
        why = "log";
    else if (p1 == p0)
        why = "empty";
    else if (unparsed_reasons.size() != u0)
        why = "unparsed";
    else if (specialization_regions.size() != r0)
        why = "specialization";
    else if (friend_names.size() != f0)
        why = "friend";
    else if (diagnostics.messages.size() + diagnostics.error_count +
                 diagnostics.warning_count !=
             d0)
        why = "diagnostic";
    else if (names.current_scope_raw() != declared_names::global_namespace ||
             names.template_parameters_in_effect.size())
        why = "scope";
    if (why)
        return;
    /* every token in one header unit's own file */
    source_location first = tokens.location(p0);
    const source_files::entry *e = tokens.files.find(first);
    if (!e || !e->unit)
        return;
    for (token_index i = p0; i < p1; i++)
        if (tokens.files.find(tokens.location(i)) != e)
            return;
    /* the nodes and children it made, relative to where it started */
    parsed_chunk &c = unit_chunk_make();
    c.start_offset = first - e->base;
    c.last_offset =
        tokens.location(static_cast<token_index>(p1.index() - 1)) - e->base;
    c.token_count = p1.index() - p0.index();
    c.token_hash = chunk_tokens_hash(tokens, p0, c.token_count);
    const syntax_node *nodes = tree.node_data();
    const syntax_child *children = tree.child_data();
    bool ok = true;
    for (size_t i = n0; i < tree.size() && ok; i++) {
        syntax_node n = nodes[i];
        n.first_child -= static_cast<uint32_t>(c0);
        n.first_token =
            static_cast<token_index>(n.first_token.index() - p0.index());
        n.end_token =
            static_cast<token_index>(n.end_token.index() - p0.index());
        ok = nodes[i].first_token >= p0 && nodes[i].end_token <= p1;
        c.nodes.append(n);
    }
    for (size_t i = c0; i < tree.child_size() && ok; i++)
        ok = chunk_child(children[i], n0, p0, p1, &c.children);
    for (size_t i = q0; i < pending.size() && ok; i++)
        ok = chunk_child(pending[i], n0, p0, p1, &c.pending);
    for (size_t i = s0; i < tree.split_tokens.size(); i++)
        c.splits.append(tree.split_tokens[i].index() - p0.index());
    for (size_t i = t0; i < tree.template_names_as_types.size(); i++)
        c.template_names.append(tree.template_names_as_types[i].index() -
                                p0.index());
    for (size_t i = 0; i + 1 < log.named_tokens.size(); i += 2) {
        c.named_tokens.append(log.named_tokens[i] - p0.index());
        c.named_tokens.append(log.name_ref(log.named_tokens[i + 1]));
    }
    if (!ok || !log.valid)
        return; /* (the chunk stays unused) */
    c.log.resize(log.entries.size());
    if (log.entries.size())
        memcpy(c.log.data(), log.entries.data(),
               log.entries.size() * sizeof(names_entry));
    c.values = log.values;
    vbuffer_append(c.strings.get(), log.strings.data(), log.strings.size());
    c.spellings.resize(log.spellings.size());
    if (log.spellings.size())
        memcpy(c.spellings.data(), log.spellings.data(),
               log.spellings.size() * sizeof(chunk_string));
    unit_chunk_add(e->unit, &c);
    chunk_count_recorded++;
    unit_chunk_count(0, c.token_count);
}

/* VCC_CHUNK_CHECK: where the parse differs from the chunk a replay would
   have used: the first node, or the first call of the log */
void parser::chunk_check(const names_log &log, size_t n0, size_t c0,
                         token_index p0, token_index p1)
{
    const parsed_chunk &c = *chunk_expected;
    source_position at = tokens.position(p0);
    bool same_nodes = tree.size() - n0 == c.nodes.size() &&
                      p1.index() - p0.index() == c.token_count;
    for (size_t i = 0; same_nodes && i < c.nodes.size(); i++) {
        const syntax_node &a = tree.node_data()[n0 + i];
        const syntax_node &b = c.nodes[i];
        same_nodes =
            a.kind == b.kind && a.child_count == b.child_count &&
            a.first_token.index() - p0.index() == b.first_token.index() &&
            a.end_token.index() - p0.index() == b.end_token.index();
    }
    (void)c0;
    if (same_nodes)
        return;
    size_t k = 0;
    while (k < log.entries.size() && k < c.log.size() &&
           log.entries[k].op == c.log[k].op &&
           log.entries[k].result == c.log[k].result &&
           log.entries[k].small == c.log[k].small &&
           log.entries[k].outs == c.log[k].outs &&
           log.entries[k].out_dependent == c.log[k].out_dependent &&
           log.entries[k].complete_contexts == c.log[k].complete_contexts)
        k++;
    fprintf(
        stderr,
        "chunk-check %s:%u: nodes %zu vs %zu, tokens %u vs %u; log %zu vs %zu, "
        "first difference at call %zu",
        at.file_name, at.line, tree.size() - n0, c.nodes.size(),
        p1.index() - p0.index(), c.token_count, log.entries.size(),
        c.log.size(), k);
    if (k < log.entries.size() && k < c.log.size()) {
        const names_entry &x = log.entries[k];
        const names_entry &y = c.log[k];
        size_t n = 0;
        const char *sp = "";
        if (y.name) {
            const chunk_string &cs = c.spellings[y.name - 1];
            sp = c.strings.data() + cs.offset;
            n = cs.length;
        }
        fprintf(stderr, ": op %d/%d result %u/%u name %.*s contexts %u/%u",
                static_cast<int>(x.op), static_cast<int>(y.op), x.result,
                y.result, static_cast<int>(n), sp, x.complete_contexts,
                y.complete_contexts);
    }
    fprintf(stderr, "\n");
    if (getenv("VCC_CHUNK_CHECK")[0] == '2') {
        for (size_t i = 0; i < log.entries.size() || i < c.log.size(); i++) {
            int xo = -1, yo = -1;
            unsigned xr = 0, yr = 0;
            if (i < log.entries.size()) {
                xo = static_cast<int>(log.entries[i].op);
                xr = log.entries[i].result;
            }
            if (i < c.log.size()) {
                yo = static_cast<int>(c.log[i].op);
                yr = c.log[i].result;
            }
            size_t n = 0;
            const char *sp = "";
            if (i < c.log.size() && c.log[i].name) {
                const chunk_string &cs = c.spellings[c.log[i].name - 1];
                sp = c.strings.data() + cs.offset;
                n = cs.length;
            }
            fprintf(stderr, "  %3zu now %2d %u  chunk %2d %u %.*s\n", i, xo, xr,
                    yo, yr, static_cast<int>(n), sp);
        }
    }
}

/* a child of a chunk's node, relative to the chunk; false for one outside
   it (then it is no chunk) */
bool parser::chunk_child(syntax_child child, size_t n0, token_index p0,
                         token_index p1, owned_array<syntax_child> *out)
{
    if (child.is_token()) {
        token_index t = token_index(child.index());
        if (t < p0 || t >= p1)
            return false;
        out->append(syntax_child::token(
            static_cast<token_index>(t.index() - p0.index())));
        return true;
    }
    node_index n = child.node();
    if (n.index() < n0)
        return false;
    out->append(syntax_child::node(
        static_cast<node_index>(static_cast<uint32_t>(n.index() - n0))));
    return true;
}

syntax_child parser::relocated_child(syntax_child child, uint32_t node_shift,
                                     uint32_t token_shift)
{
    if (child.is_token())
        return syntax_child::token(static_cast<token_index>(
            token_index(child.index()).index() + token_shift));
    return syntax_child::node(
        static_cast<node_index>(child.node().index() + node_shift));
}

} // namespace cplusplus
