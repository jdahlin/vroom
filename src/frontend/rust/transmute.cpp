/*
 * transmute.cpp: whether the bytes of one type are those of another
 * (core::mem::TransmuteFrom).
 *
 * A type is a machine that reads its values byte by byte: from each of its
 * states edges for the bytes that may come next, one for a byte that need not
 * be initialized (padding, a MaybeUninit), and one for a whole reference.  Src
 * may be a Dst if Dst's machine, which is in several states at once, accepts
 * whatever Src's may read; where validity is assumed, something of it.
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <utility>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

struct Edge {
    enum class Kind : uint8_t {
        Skip, /* reads nothing */
        Byte, /* from first to last */
        Unset,
        Reference, /* of a `type` */
    };
    Kind kind = Kind::Skip;
    uint8_t first = 0, last = UINT8_MAX;
    uint32_t to = 0;
    const Type *type = nullptr;
    int32_t next = -1; /* of the same state */
};

/* its states are numbers; 0 is where it starts, 1 where it ends */
struct Machine {
    struct State {
        int32_t first_edge = -1;
        bool ends = false; /* the end is reached from here */
    };
    static constexpr uint32_t end = 1, most_states = 2048;
    OwnedArray<State> states;
    OwnedArray<Edge> edges;

    Machine()
    {
        states.push_back({});
        states.push_back({});
    }
    uint32_t state()
    {
        states.push_back({});
        return states.size() - 1;
    }
    void add(uint32_t from, Edge e)
    {
        e.next = states[from].first_edge;
        states[from].first_edge = static_cast<int32_t>(edges.size());
        edges.push_back(e);
    }
    void find_ends();
    bool is_too_large() const
    {
        return states.size() > most_states;
    }
    bool is_empty() const
    {
        return !states[0].ends;
    }
};

/* states' edges lead to later ones, but for the end */
void Machine::find_ends()
{
    states[end].ends = true;
    bool goes_on = true;
    while (goes_on) {
        goes_on = false;
        for (size_t n = states.size(); n-- > 0;) {
            bool ends = states[n].ends;
            for (int32_t i = states[n].first_edge; i >= 0 && !ends;
                 i = edges[static_cast<size_t>(i)].next)
                ends = states[edges[static_cast<size_t>(i)].to].ends;
            goes_on = goes_on || ends != states[n].ends;
            states[n].ends = ends;
        }
    }
}

struct Assumed {
    bool alignment = false, safety = false, validity = false;
};

/* a field, or an enum's tag of `size` bytes */
struct Piece {
    uint64_t offset = 0, size = 0;
    Type *type = nullptr;
    Bits tag = 0;
};

} // namespace

class TransmuteSearch
{
  public:
    TransmuteSearch(Program &of, Assumed what) : program(of), assumed(what)
    {
    }
    bool may_be(Type *from, Type *to);
    /* the references */
    bool may_refer(const Type &from, const Type &to);

  private:
    struct Pair {
        const Type *from = nullptr, *to = nullptr;
    };
    /* t's values from the state `from` to the state `to`; false: they are not
       known */
    bool read(Machine &m, Type *t, uint32_t from, uint32_t to);
    bool read_adt(Machine &m, Type *t, uint32_t from, uint32_t to);
    bool read_pieces(Machine &m, OwnedArray<Piece> &pieces, uint64_t size,
                     uint32_t from, uint32_t to);
    static uint32_t read_unset(Machine &m, uint32_t from, uint64_t count);
    static uint32_t read_number(Machine &m, uint32_t from, Bits number,
                                uint64_t size);

    Program &program;
    Assumed assumed;
    bool is_target = false; /* what is read is Dst */
    /* asked of already: what refers to itself is taken to hold */
    OwnedArray<Pair> asked;
};

/* one of Src's states against a set of Dst's */
class MachineMatch
{
  public:
    MachineMatch(TransmuteSearch &by, Pool &memory, const Machine &of,
                 const Machine &into, bool any)
        : search(by), pool(memory), source(of), target(into), is_any(any)
    {
        for (size_t n = 0; n < source.states.size(); n++)
            known.push_back(nullptr);
    }
    bool matches();

  private:
    using States = OwnedArray<uint32_t>;
    struct Answer {
        List<uint32_t> of;
        bool is = false;
        const Answer *next = nullptr;
    };
    bool matches(uint32_t state, const States &against);
    bool matches_edges(uint32_t state, const States &against);
    bool matches_edge(const Edge &e, const States &against);
    bool matches_bytes(const Edge &e, const States &against);
    /* the states that `against` goes to by what e reads (of a byte, its
       first); is_padding: a Src has it */
    States after(const States &against, const Edge &e, bool is_padding);
    void enter(uint32_t state, States &out) const;

    TransmuteSearch &search;
    Pool &pool;
    const Machine &source, &target;
    bool is_any; /* one value of Src's is enough */
    /* by Src's states */
    OwnedArray<const Answer *> known;
};

void MachineMatch::enter(uint32_t state, States &out) const
{
    if (!target.states[state].ends)
        return;
    for (const uint32_t other : out)
        if (other == state)
            return;
    out.push_back(state);
    for (int32_t i = target.states[state].first_edge; i >= 0;) {
        const Edge &e = target.edges[static_cast<size_t>(i)];
        if (e.kind == Edge::Kind::Skip)
            enter(e.to, out);
        i = e.next;
    }
}

MachineMatch::States MachineMatch::after(const States &against, const Edge &e,
                                         bool is_padding)
{
    States out;
    for (const uint32_t state : against)
        for (int32_t i = target.states[state].first_edge; i >= 0;) {
            const Edge &own = target.edges[static_cast<size_t>(i)];
            i = own.next;
            bool takes = false;
            if (own.kind == Edge::Kind::Unset)
                takes =
                    e.kind == Edge::Kind::Unset || e.kind == Edge::Kind::Byte;
            else if (own.kind == e.kind && e.kind == Edge::Kind::Byte)
                takes = own.first <= e.first && e.first <= own.last;
            else if (own.kind == e.kind && e.kind == Edge::Kind::Reference)
                takes = search.may_refer(*e.type, *own.type);
            /* (one that is not initialized may be what is wanted) */
            else if (is_padding)
                takes = own.kind == Edge::Kind::Byte;
            if (takes)
                enter(own.to, out);
        }
    std::sort(out.begin(), out.end(),
              [](uint32_t x, uint32_t y) { return x < y; });
    return out;
}

/* e's bytes, by the runs that Dst's edges do not tell apart */
bool MachineMatch::matches_bytes(const Edge &e, const States &against)
{
    bool is = !is_any;
    uint32_t first = e.first;
    while (first <= e.last) {
        uint32_t next = uint32_t{e.last} + 1;
        for (const uint32_t state : against)
            for (int32_t i = target.states[state].first_edge; i >= 0;) {
                const Edge &own = target.edges[static_cast<size_t>(i)];
                i = own.next;
                if (own.kind != Edge::Kind::Byte)
                    continue;
                if (own.first > first)
                    next = std::min(next, uint32_t{own.first});
                else if (own.last >= first)
                    next = std::min(next, uint32_t{own.last} + 1);
            }
        Edge run = e;
        run.first = static_cast<uint8_t>(first);
        const bool one = matches(e.to, after(against, run, false));
        if (is_any)
            is = is || one;
        else
            is = is && one;
        first = next;
    }
    return is;
}

bool MachineMatch::matches_edge(const Edge &e, const States &against)
{
    switch (e.kind) {
    case Edge::Kind::Skip:
        return matches(e.to, against);
    case Edge::Kind::Byte:
        return matches_bytes(e, against);
    case Edge::Kind::Unset:
    case Edge::Kind::Reference:
        break;
    }
    return matches(e.to,
                   after(against, e, is_any && e.kind == Edge::Kind::Unset));
}

bool MachineMatch::matches_edges(uint32_t state, const States &against)
{
    /* (what is behind the end of a Src is not initialized) */
    if (state == Machine::end)
        return matches(state,
                       after(against, {.kind = Edge::Kind::Unset}, false));
    bool is = !is_any;
    for (int32_t i = source.states[state].first_edge; i >= 0;) {
        const Edge &e = source.edges[static_cast<size_t>(i)];
        i = e.next;
        if (!source.states[e.to].ends)
            continue;
        const bool one = matches_edge(e, against);
        if (is_any)
            is = is || one;
        else
            is = is && one;
    }
    return is;
}

bool MachineMatch::matches(uint32_t state, const States &against)
{
    if (against.empty())
        return false;
    for (const uint32_t other : against)
        if (other == Machine::end)
            return true;
    for (const Answer *one = known[state]; one; one = one->next) {
        bool is_same = one->of.count == against.size();
        for (uint32_t i = 0; is_same && i < one->of.count; i++)
            is_same = one->of[i] == against[i];
        if (is_same)
            return one->is;
    }
    auto *made = pool.make<Answer>();
    made->of = pool.list(against);
    made->is = matches_edges(state, against);
    made->next = known[state];
    known[state] = made;
    return made->is;
}

bool MachineMatch::matches()
{
    States first;
    enter(0, first);
    return matches(0, first);
}

/* ---- a type's machine ---- */

uint32_t TransmuteSearch::read_unset(Machine &m, uint32_t from, uint64_t count)
{
    for (uint64_t n = 0; n < count && !m.is_too_large(); n++) {
        const uint32_t next = m.state();
        m.add(from, {.kind = Edge::Kind::Unset, .to = next});
        from = next;
    }
    return from;
}

uint32_t TransmuteSearch::read_number(Machine &m, uint32_t from, Bits number,
                                      uint64_t size)
{
    constexpr uint32_t bits_per_byte = 8;
    for (uint64_t n = 0; n < size; n++) {
        const uint32_t next = m.state();
        const auto byte = static_cast<uint8_t>(number);
        m.add(from, {.kind = Edge::Kind::Byte,
                     .first = byte,
                     .last = byte,
                     .to = next});
        number >>= bits_per_byte;
        from = next;
    }
    return from;
}

bool TransmuteSearch::read_pieces(Machine &m, OwnedArray<Piece> &pieces,
                                  uint64_t size, uint32_t from, uint32_t to)
{
    /* (what has no size before what begins where it is) */
    std::sort(pieces.begin(), pieces.end(), [](const Piece &x, const Piece &y) {
        if (x.offset != y.offset)
            return x.offset < y.offset;
        return x.size < y.size;
    });
    uint64_t offset = 0;
    for (const Piece &piece : pieces) {
        from = read_unset(m, from, piece.offset - offset);
        if (!piece.type) {
            from = read_number(m, from, piece.tag, piece.size);
        } else {
            const uint32_t next = m.state();
            if (!read(m, piece.type, from, next))
                return false;
            from = next;
        }
        offset = piece.offset + piece.size;
    }
    from = read_unset(m, from, size - offset);
    m.add(from, {.to = to});
    return true;
}

static Bits tag_of(const Variant &v)
{
    if (v.adt->has_wide_tag)
        return v.bits;
    return static_cast<uint64_t>(v.value);
}

bool TransmuteSearch::read_adt(Machine &m, Type *t, uint32_t from, uint32_t to)
{
    const Adt &a = *t->adt;
    /* (its fields may say more of it than their types do) */
    if (is_target && !assumed.safety)
        return true;
    const Layout &layout = program.layout_of(t);
    OwnedArray<Piece> pieces;
    if (a.is_union) {
        for (const FieldLayout &field : layout.variants[0]) {
            pieces.clear();
            pieces.push_back({.size = program.layout_of(field.type).size,
                              .type = field.type});
            if (!read_pieces(m, pieces, layout.size, from, to))
                return false;
        }
        return true;
    }
    uint64_t tag_size = codegen::gen::scalar_size(layout.own_tag);
    if (a.has_wide_tag)
        tag_size *= 2;
    for (const Variant &v : a.variants) {
        if (!layout.may_be(v.index))
            continue;
        pieces.clear();
        for (const FieldLayout &field : layout.variants[v.index])
            pieces.push_back({.offset = field.offset,
                              .size = program.layout_of(field.type).size,
                              .type = field.type});
        if (layout.is_tagless && v.index != layout.largest)
            pieces.push_back(
                {.offset = layout.tag.offset,
                 .size = codegen::gen::scalar_size(layout.tag.scalar),
                 .tag = layout.value_of(v.index)});
        else if (a.is_enum && !layout.is_single && !layout.is_tagless)
            pieces.push_back({.size = tag_size, .tag = tag_of(v)});
        if (!read_pieces(m, pieces, layout.size, from, to))
            return false;
    }
    return true;
}

bool TransmuteSearch::read(Machine &m, Type *t, uint32_t from, uint32_t to)
{
    t = TypeTable::known(t);
    if (m.is_too_large())
        return false;
    switch (t->kind) {
    case Type::Kind::Never:
        return true;
    case Type::Kind::Bool:
        m.add(from, {.kind = Edge::Kind::Byte, .last = 1, .to = to});
        return true;
    case Type::Kind::Character: {
        /* (up to 0xD7FF, from 0xE000, and from 0x10000 to 0x10FFFF) */
        struct Range {
            uint8_t first, last, third_first, third_last;
        };
        constexpr auto ranges = std::to_array<Range>({
            {.first = 0, .last = 0xD7, .third_first = 0, .third_last = 0},
            {.first = 0xE0, .last = 0xFF, .third_first = 0, .third_last = 0},
            {.first = 0, .last = 0xFF, .third_first = 1, .third_last = 0x10},
        });
        for (const Range &r : ranges) {
            const uint32_t second = m.state(), third = m.state(),
                           fourth = m.state();
            m.add(from, {.kind = Edge::Kind::Byte, .to = second});
            m.add(second, {.kind = Edge::Kind::Byte,
                           .first = r.first,
                           .last = r.last,
                           .to = third});
            m.add(third, {.kind = Edge::Kind::Byte,
                          .first = r.third_first,
                          .last = r.third_last,
                          .to = fourth});
            m.add(fourth, {.kind = Edge::Kind::Byte, .last = 0, .to = to});
        }
        return true;
    }
    case Type::Kind::Integer:
    case Type::Kind::Float: {
        const uint64_t size = program.layout_of(t).size;
        for (uint64_t n = 0; n < size; n++) {
            const uint32_t next = m.state();
            m.add(from, {.kind = Edge::Kind::Byte, .to = next});
            from = next;
        }
        m.add(from, {.to = to});
        return true;
    }
    case Type::Kind::Reference:
        m.add(from, {.kind = Edge::Kind::Reference, .to = to, .type = t});
        return !program.unsized_tail(t->element);
    case Type::Kind::Array:
        for (uint64_t n = 0; n < t->length; n++) {
            const uint32_t next = m.state();
            if (!read(m, t->element, from, next))
                return false;
            from = next;
        }
        m.add(from, {.to = to});
        return true;
    case Type::Kind::Tuple: {
        OwnedArray<Piece> pieces;
        const Layout &layout = program.layout_of(t);
        for (const FieldLayout &field : layout.variants[0])
            pieces.push_back({.offset = field.offset,
                              .size = program.layout_of(field.type).size,
                              .type = field.type});
        return read_pieces(m, pieces, layout.size, from, to);
    }
    case Type::Kind::Adt:
        return read_adt(m, t, from, to);
    default:
        /* (a pointer's validity is not settled) */
        return false;
    }
}

/* ---- the question ---- */

bool TransmuteSearch::may_refer(const Type &from, const Type &to)
{
    if (to.is_mutable && !from.is_mutable)
        return false;
    /* (a shared UnsafeCell may be written behind the reference) */
    if ((!to.is_mutable && program.has_cell(to.element)) ||
        (!from.is_mutable && program.has_cell(from.element)))
        return false;
    const Layout &source = program.layout_of(from.element);
    const Layout &target = program.layout_of(to.element);
    if (source.size < target.size ||
        (!assumed.alignment && source.align < target.align))
        return false;
    /* (what is written there is a Src again) */
    return may_be(from.element, to.element) &&
           (!to.is_mutable || may_be(to.element, from.element));
}

bool TransmuteSearch::may_be(Type *from, Type *to)
{
    from = TypeTable::known(from);
    to = TypeTable::known(to);
    for (const Pair &p : asked)
        if (p.from == from && p.to == to)
            return true;
    asked.push_back({.from = from, .to = to});
    if (program.unsized_tail(from) || program.unsized_tail(to))
        return false;
    Machine source, target;
    is_target = false;
    if (!read(source, from, 0, Machine::end))
        return false;
    is_target = true;
    if (!read(target, to, 0, Machine::end))
        return false;
    source.find_ends();
    target.find_ends();
    if (source.is_empty())
        return true;
    return MachineMatch(*this, program.unit.pool, source, target,
                        assumed.validity)
        .matches();
}

/* Dst: TransmuteFrom<Src, ASSUME> */
Match Program::is_transmutable(const TraitRef &wanted)
{
    if (wanted.arguments.count < 3)
        return Match::None;
    Type *to = types.resolve(wanted.self(), false);
    Type *from = types.resolve(wanted.arguments[1], false);
    const Type *what = types.resolve(wanted.arguments[2], false);
    if (to->has_unknown || from->has_unknown || what->has_unknown)
        return Match::Several;
    if (is_for_any &&
        (to->has_parameter || from->has_parameter || what->has_parameter))
        return Match::One;
    what = types.erase(types.resolve(wanted.arguments[2], false));
    /* (alignment, lifetimes, safety, validity) */
    if (!what->is(Type::Kind::Constant) || what->arguments.count < 4)
        return Match::None;
    const Assumed assumed{.alignment = what->arguments[0]->length != 0,
                          .safety = what->arguments[2]->length != 0,
                          .validity = what->arguments[3]->length != 0};
    TransmuteSearch search(*this, assumed);
    /* (a type that is too big has no layout, which is no error here) */
    const bool outer = std::exchange(wants_shapes, true);
    const bool may_be = search.may_be(types.erase(from), types.erase(to));
    wants_shapes = outer;
    if (may_be)
        return Match::One;
    return Match::None;
}

} // namespace rust

} // extern "C++"
