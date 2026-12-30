/*
 * exhaustive.cpp: whether patterns match every value of a type
 * (reference.expressions.match.exhaustive): Maranget's algorithm, "Warnings
 * for pattern matching" (JFP 17, 2007).
 *
 * A row is what is left to match of one arm, a pattern for each of the
 * columns' types.  The first column's type is taken apart: for each of its
 * constructors, or run of integers no row tells apart, the rows that match
 * it go on with its fields as columns.  A value is missed when no row is
 * left for one.  References are looked through: they have one constructor.
 */
module;

#include <algorithm>
#include <stddef.h>
#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* null: matches anything */
struct Row : List<Pattern *> {
    /* the pattern that a value is looked for that only it matches */
    bool is_wanted = false;
};

/* is_valid: what is there is a value of the type for certain, as nothing is
   that has only been referred to.  Only then is `!` known to have none */
struct Column {
    Type *type = nullptr;
    bool is_valid = false;
    /* all that is matched, and it is `!` or an enum without variants */
    bool is_nothing = false;
    /* a field that the patterns' module does not see: nor that it has none */
    bool is_hidden = false;
};

/* an alternative of a pattern, and the one it is written in */
struct Choice {
    const Pattern *of = nullptr;
    uint32_t which = 0;
    const Choice *outer = nullptr;
};

class CoverageSearch
{
  public:
    explicit CoverageSearch(Program &of, const Module &in)
        : program(of), module(in)
    {
        may_omit = of.unit.has_feature(*in.root(), "exhaustive_patterns");
    }
    /* some value of the columns' types is in none of the rows; if one of them
       is the wanted one, in that alone */
    bool misses(const OwnedArray<Row> &unexpanded, List<Column> columns);
    bool is_too_large() const
    {
        return steps > most_steps;
    }
    const Variant *missing = nullptr;
    /* whether there is a wanted row, and which alternative of this pattern is
       meant there; another row that has it has those before */
    bool wants = false;
    const Choice *chosen = nullptr;

  private:
    static constexpr uint32_t most_steps = 200000;
    static Type *looked_through(Type *t)
    {
        while (t->is(Type::Kind::Reference))
            t = t->element;
        return t;
    }
    static Pattern *looked_through(Pattern *p);
    /* what the first column's patterns say of its type */
    static Column looked_through(const OwnedArray<Row> &rows, Column c);
    void expand(Row row, OwnedArray<Row> &out);
    Row tail_after(Row row, const Pattern *head, uint32_t fields);
    bool misses_variant(const OwnedArray<Row> &rows, List<Column> columns,
                        const Variant *v);
    bool misses_number(const OwnedArray<Row> &rows, List<Column> columns);
    bool misses_length(const OwnedArray<Row> &rows, List<Column> columns);
    /* no value of t can be made: one of its parts is `!` or an enum without
       variants */
    bool is_uninhabited(Type *t);
    bool are_uninhabited(Type *t, const Variant &v);
    /* no value of the column's has to be thought of */
    bool may_leave_out(Column c);
    bool misses_rest(const OwnedArray<Row> &rows, List<Column> columns);
    bool misses_literal(const OwnedArray<Row> &rows, List<Column> columns);

    Program &program;
    const Module &module; /* the patterns' */
    bool may_omit = false;
    uint32_t steps = 0;
    uint32_t depth = 0, type_depth = 0;
};

bool CoverageSearch::are_uninhabited(Type *t, const Variant &v)
{
    bool found = false;
    for (uint32_t i = 0; i < v.fields.count && !found; i++)
        found = sees(&module, v.fields[i].visibility) &&
                is_uninhabited(program.field_type(t, v, i));
    return found;
}

bool CoverageSearch::is_uninhabited(Type *t)
{
    constexpr uint32_t deepest = 20;
    t = TypeTable::known(t);
    if (t->is(Type::Kind::Never))
        return true;
    if (type_depth >= deepest || is_too_large())
        return false;
    type_depth++;
    steps++;
    bool found = false;
    if (t->is(Type::Kind::Tuple)) {
        for (Type *element : t->arguments)
            found = found || is_uninhabited(element);
    } else if (t->is(Type::Kind::Array)) {
        found = t->length && is_uninhabited(t->element);
    } else if (t->is(Type::Kind::Adt) && !t->adt->is_union) {
        found = !is_open_to(module, *t->adt, t->adt->is_open);
        for (const Variant &v : t->adt->variants)
            found = found && are_uninhabited(t, v);
    }
    type_depth--;
    return found;
}

bool CoverageSearch::may_leave_out(Column c)
{
    /* (an arm for what there is none of may be there all the same) */
    bool may = c.is_nothing || may_omit;
    if (wants)
        may = may && c.is_valid;
    else
        may = may || c.is_valid;
    if (!may || c.is_hidden)
        return false;
    return is_uninhabited(c.type);
}

Pattern *CoverageSearch::looked_through(Pattern *p)
{
    while (p) {
        if (p->known)
            p = p->known;
        else if (p->kind == Pattern::Kind::Reference ||
                 p->kind == Pattern::Kind::Dereferenced ||
                 p->kind == Pattern::Kind::Binding)
            p = p->element;
        else if (p->kind == Pattern::Kind::Wildcard)
            p = nullptr;
        else
            break;
    }
    return p;
}

Column CoverageSearch::looked_through(const OwnedArray<Row> &rows, Column c)
{
    for (Row row : rows) {
        const Pattern *p = row[0];
        Type *inner = nullptr;
        while (p && !p->known) {
            if (p->kind == Pattern::Kind::Dereferenced)
                inner = p->element->type;
            else if (p->kind == Pattern::Kind::Or && !p->alternatives.empty()) {
                p = p->alternatives[0];
                continue;
            }
            p = p->element;
        }
        if (inner)
            return {.type = looked_through(TypeTable::known(inner))};
    }
    Type *t = looked_through(c.type);
    if (t != c.type)
        return {.type = t};
    return c;
}

static bool is_bytes(const Pattern &p)
{
    return p.kind == Pattern::Kind::Literal && p.first &&
           p.first->kind == Expression::Kind::ByteString;
}

/* b"ab" as [b'a', b'b'] */
Pattern *bytes_pattern(Unit &unit, const Pattern &p)
{
    OwnedArray<FieldPattern> fields;
    for (const uint8_t byte : p.first->text) {
        auto *element = unit.pool.make<Pattern>();
        element->kind = Pattern::Kind::Literal;
        element->at = p.at;
        element->low = element->high = byte;
        element->first = unit.pool.make<Expression>();
        element->first->kind = Expression::Kind::Integer;
        element->first->at = p.at;
        element->first->value = byte;
        fields.push_back(
            {.position = fields.size(), .at = p.at, .pattern = element});
    }
    auto *made = unit.pool.make<Pattern>();
    made->kind = Pattern::Kind::Slice;
    made->at = p.at;
    made->fields = unit.pool.list(fields);
    return made;
}

/* row with its first pattern's alternatives each a row */
void CoverageSearch::expand(Row row, OwnedArray<Row> &out)
{
    Pattern *head = looked_through(row[0]);
    Row made{program.unit.pool.list(row.items, row.count), row.is_wanted};
    made[0] = head;
    if (!head || head->kind != Pattern::Kind::Or) {
        out.push_back(made);
        return;
    }
    for (uint32_t n = 0; n < head->alternatives.count; n++) {
        /* (of what is asked about only the alternative that is) */
        bool is_there = true;
        for (const Choice *c = chosen; c; c = c->outer)
            if (c->of == head)
                is_there = n == c->which || (n < c->which && !row.is_wanted);
        if (!row.is_wanted && chosen && chosen->of == head)
            is_there = n < chosen->which;
        if (!is_there)
            continue;
        made[0] = head->alternatives[n];
        expand(made, out);
    }
}

/* the fields head has patterns for, then the row after it */
Row CoverageSearch::tail_after(Row row, const Pattern *head, uint32_t fields)
{
    OwnedArray<Pattern *> made;
    for (uint32_t i = 0; i < fields; i++)
        made.push_back(nullptr);
    if (head)
        for (const FieldPattern &f : head->fields) {
            if (f.is_rest)
                continue;
            uint32_t position = f.position;
            if (head->kind == Pattern::Kind::Slice && f.from_end)
                position = fields - f.from_end;
            made[position] = f.pattern;
        }
    for (uint32_t i = 1; i < row.count; i++)
        made.push_back(row[i]);
    return {program.unit.pool.list(made), row.is_wanted};
}

/* v: the constructor; null: a tuple's */
bool CoverageSearch::misses_variant(const OwnedArray<Row> &rows,
                                    List<Column> columns, const Variant *v)
{
    const Type *t = columns[0].type;
    OwnedArray<Column> fields;
    if (v) {
        for (uint32_t i = 0; i < v->fields.count; i++)
            fields.push_back(
                {.type = program.field_type(columns[0].type, *v, i),
                 .is_valid = columns[0].is_valid && !v->adt->is_union,
                 .is_hidden = !sees(&module, v->fields[i].visibility)});
    } else {
        for (Type *element : t->arguments)
            fields.push_back(
                {.type = element, .is_valid = columns[0].is_valid});
    }
    auto count = fields.size();
    for (uint32_t i = 1; i < columns.count; i++)
        fields.push_back(columns[i]);
    OwnedArray<Row> left;
    for (Row row : rows)
        if (!row[0] || !v || row[0]->variant == v)
            left.push_back(tail_after(row, row[0], count));
    return misses(left, program.unit.pool.list(fields));
}

static Row rest_of(Row row)
{
    return {{.items = row.items + 1, .count = row.count - 1}, row.is_wanted};
}

/* whether a and b, strings or numbers of a type that has no last one, are the
   same */
static bool is_same_literal(const Pattern &a, const Pattern &b)
{
    if (a.kind != Pattern::Kind::Literal || b.kind != Pattern::Kind::Literal ||
        !a.first || !b.first || a.low != b.low || a.high != b.high ||
        a.first->kind != b.first->kind ||
        (a.first->kind != Expression::Kind::String &&
         a.first->kind != Expression::Kind::ByteString))
        return false;
    const List<uint8_t> &one = a.first->text, &other = b.first->text;
    return one.count == other.count &&
           std::equal(one.begin(), one.end(), other.begin());
}

/* a value that the wanted row's literal is, or one of no row's */
bool CoverageSearch::misses_literal(const OwnedArray<Row> &rows,
                                    List<Column> columns)
{
    const List<Column> others{.items = columns.items + 1,
                              .count = columns.count - 1};
    for (Row row : rows) {
        if (!row.is_wanted || !row[0])
            continue;
        OwnedArray<Row> left;
        for (Row other : rows)
            if (!other[0] || (other.items == row.items) ||
                is_same_literal(*other[0], *row[0]))
                left.push_back(rest_of(other));
        if (misses(left, others))
            return true;
    }
    return misses_rest(rows, columns);
}

/* only the rows that match anything here */
bool CoverageSearch::misses_rest(const OwnedArray<Row> &rows,
                                 List<Column> columns)
{
    OwnedArray<Row> left;
    for (Row row : rows)
        if (!row[0])
            left.push_back(rest_of(row));
    return misses(left,
                  {.items = columns.items + 1, .count = columns.count - 1});
}

/* how many elements p, a slice pattern, has patterns for */
static uint32_t length_of(const Pattern &p)
{
    uint32_t count = p.fields.count;
    for (const FieldPattern &f : p.fields)
        if (f.is_rest)
            count--;
    return count;
}

/* an array or a slice: its lengths are its constructors.  Those longer than
   any pattern are as the first such one is */
bool CoverageSearch::misses_length(const OwnedArray<Row> &rows,
                                   List<Column> columns)
{
    const Type *t = columns[0].type;
    uint32_t most = 0;
    for (Row row : rows)
        if (row[0])
            most = std::max(most, length_of(*row[0]) + 1);
    uint32_t least = 0;
    if (t->is(Type::Kind::Array)) {
        most = static_cast<uint32_t>(std::min<uint64_t>(most, t->length));
        least = most;
    }
    for (uint32_t length = least; length <= most; length++) {
        OwnedArray<Column> fields;
        for (uint32_t i = 0; i < length; i++)
            fields.push_back(
                {.type = t->element, .is_valid = columns[0].is_valid});
        for (uint32_t i = 1; i < columns.count; i++)
            fields.push_back(columns[i]);
        OwnedArray<Row> left;
        for (Row row : rows) {
            const Pattern *head = row[0];
            if (!head || length_of(*head) == length ||
                (head->has_rest && length_of(*head) < length))
                left.push_back(tail_after(row, head, length));
        }
        if (misses(left, program.unit.pool.list(fields)))
            return true;
        if (is_too_large())
            return false;
    }
    return false;
}

bool CoverageSearch::misses_number(const OwnedArray<Row> &rows,
                                   List<Column> columns)
{
    const Type *t = columns[0].type;
    /* compared as unsigned, a signed one's order moved to start at 0 */
    Bits bias = 0, first = 0, last = 1;
    if (t->is(Type::Kind::Integer)) {
        if (t->is_signed)
            bias = Bits{1} << 127;
        first = integer_least(*t) ^ bias;
        last = integer_greatest(*t) ^ bias;
    } else if (t->is(Type::Kind::Character)) {
        last = 0x10ffff;
    }
    OwnedArray<Bits> starts;
    starts.push_back(first);
    if (t->is(Type::Kind::Character)) {
        /* (the surrogates, which are no characters) */
        starts.push_back(0xd800);
        starts.push_back(0xe000);
    }
    for (Row row : rows) {
        if (!row[0])
            continue;
        starts.push_back(row[0]->low ^ bias);
        if ((row[0]->high ^ bias) != last)
            starts.push_back((row[0]->high ^ bias) + 1);
    }
    std::sort(starts.data(), starts.data() + starts.size(),
              [](Bits a, Bits b) { return a < b; });
    for (size_t i = 0; i < starts.size(); i++) {
        Bits at = starts[i];
        bool is_surrogate =
            t->is(Type::Kind::Character) && at >= 0xd800 && at < 0xe000;
        if ((i && at == starts[i - 1]) || is_surrogate)
            continue;
        OwnedArray<Row> left;
        for (Row row : rows)
            if (!row[0] ||
                ((row[0]->low ^ bias) <= at && at <= (row[0]->high ^ bias)))
                left.push_back(rest_of(row));
        if (misses(left,
                   {.items = columns.items + 1, .count = columns.count - 1}))
            return true;
    }
    if (!t->is(Type::Kind::Integer) || !t->is_size)
        return false;
    /* what a usize or an isize has beyond 64 bits, which only a range without
       that end is for */
    OwnedArray<Row> above, below;
    for (Row row : rows) {
        const bool is_range = row[0] && row[0]->kind == Pattern::Kind::Range;
        if (!row[0] || (is_range && !row[0]->last))
            above.push_back(rest_of(row));
        if (!row[0] || (is_range && !row[0]->first))
            below.push_back(rest_of(row));
    }
    const List<Column> others{.items = columns.items + 1,
                              .count = columns.count - 1};
    return misses(above, others) || (t->is_signed && misses(below, others));
}

bool CoverageSearch::misses(const OwnedArray<Row> &unexpanded,
                            List<Column> columns)
{
    uint32_t wanted = 0;
    for (const Row &row : unexpanded)
        if (row.is_wanted)
            wanted++;
    if (wants && !wanted)
        return false;
    if (!columns.count)
        return unexpanded.size() == wanted;
    if (is_too_large())
        return false;
    steps++;
    OwnedArray<Row> rows;
    bool tells_apart = false;
    for (Row row : unexpanded)
        expand(row, rows);
    for (Row row : rows)
        tells_apart = tells_apart || row[0];
    columns = program.unit.pool.list(columns.items, columns.count);
    columns[0].type = TypeTable::known(columns[0].type);
    /* (the impl's own result, where the trait's says `impl A`) */
    if (columns[0].type->is(Type::Kind::Opaque) &&
        columns[0].type->function->trait)
        if (Type *own = program.refined_result(*columns[0].type))
            columns[0].type = own;
    const bool is_reference = columns[0].type->is(Type::Kind::Reference);
    columns[0] = looked_through(unexpanded, columns[0]);
    const Type *t = columns[0].type;
    bool is_top = depth == 0;
    /* (no list of b"..." alone has every slice) */
    bool are_bytes = t->is(Type::Kind::Slice);
    for (Row row : rows)
        are_bytes = are_bytes && (!row[0] || is_bytes(*row[0]));
    /* (a reference to what has no value may be there) */
    if (!tells_apart || are_bytes)
        return misses_literal(rows, columns) &&
               (is_reference || !may_leave_out(columns[0]));
    for (Row row : rows)
        if (row[0] && is_bytes(*row[0]))
            row[0] = bytes_pattern(program.unit, *row[0]);
    depth++;
    bool found = false;
    switch (t->kind) {
    case Type::Kind::Adt:
        /* (one that a later version of its crate may have) */
        if (is_open_to(module, *t->adt, t->adt->is_open) &&
            misses_rest(rows, columns)) {
            found = true;
            break;
        }
        for (const Variant &v : t->adt->variants) {
            found = misses_variant(rows, columns, &v);
            if (found && is_top && t->adt->is_enum)
                missing = &v;
            if (found)
                break;
        }
        break;
    case Type::Kind::Tuple:
        found = misses_variant(rows, columns, nullptr);
        break;
    case Type::Kind::Array:
    case Type::Kind::Slice:
        found = misses_length(rows, columns);
        break;
    case Type::Kind::Bool:
    case Type::Kind::Integer:
    case Type::Kind::Character:
        found = misses_number(rows, columns);
        break;
    default: /* a string, a float: no list of patterns has them all */
        found = misses_literal(rows, columns);
        break;
    }
    depth--;
    return found;
}

/* ---- whether what is matched is certain to have a value ---- */

static bool is_valid(const Expression *e)
{
    for (;;) {
        switch (e->kind) {
        case Expression::Kind::Dereference:
            return false;
        case Expression::Kind::Field:
            if (e->peeled || used_type(e->left)->is(Type::Kind::Reference) ||
                (e->variant && e->variant->adt->is_union))
                return false;
            if (const Type *of = TypeTable::known(used_type(e->left));
                of->is(Type::Kind::Adt) && of->adt->is_union)
                return false;
            e = e->left;
            break;
        case Expression::Kind::Cast:
            if (TypeTable::known(e->type) != used_type(e->left))
                return true;
            e = e->left;
            break;
        case Expression::Kind::Index:
            if (e->peeled)
                return false;
            e = e->left;
            break;
        default:
            return true;
        }
    }
}

static Column column_of(const Matched &m)
{
    const Type &t = *TypeTable::known(m.type);
    const bool is_enum = t.is(Type::Kind::Adt) && t.adt->is_enum;
    return {.type = m.type,
            .is_valid = !m.value || is_valid(m.value),
            .is_nothing = t.is(Type::Kind::Never) ||
                          (is_enum && t.adt->variants.empty())};
}

Coverage patterns_cover(Program &program, const Module &in,
                        const OwnedArray<Pattern *> &patterns,
                        const Matched &matched, const Variant *&missing)
{
    CoverageSearch search(program, in);
    OwnedArray<Row> rows;
    for (Pattern *p : patterns)
        rows.push_back({program.unit.pool.list(&p, 1), false});
    Column column = column_of(matched);
    bool misses = search.misses(rows, {.items = &column, .count = 1});
    if (search.is_too_large())
        return Coverage::TooLarge;
    if (!misses)
        return Coverage::All;
    missing = search.missing;
    return Coverage::Missing;
}

/* ---- what no value reaches ---- */

namespace
{

class UnreachedPatterns
{
  public:
    UnreachedPatterns(Program &of, const Module &where, const Matched &matched)
        : program(of), in(where), column(column_of(matched))
    {
    }
    void arm(Pattern *p, bool is_guarded);
    /* the alternatives in part, which is p or in it */
    void parts(Pattern *p, Pattern *part, bool is_guarded,
               const Choice *within = nullptr);

  private:
    /* whether a value matches p, or the one alternative of a pattern in it,
       and none of those before it */
    bool is_reached(Pattern *p, const Choice *chosen, bool is_guarded);

    Program &program;
    const Module &in;
    Column column;
    OwnedArray<Pattern *> before;
};

bool UnreachedPatterns::is_reached(Pattern *p, const Choice *chosen,
                                   bool is_guarded)
{
    CoverageSearch search(program, in);
    search.wants = true;
    search.chosen = chosen;
    OwnedArray<Row> rows;
    for (Pattern *other : before)
        rows.push_back({program.unit.pool.list(&other, 1), false});
    if (chosen && !is_guarded)
        rows.push_back({program.unit.pool.list(&p, 1), false});
    rows.push_back({program.unit.pool.list(&p, 1), true});
    return search.misses(rows, {.items = &column, .count = 1}) ||
           search.is_too_large();
}

void UnreachedPatterns::parts(Pattern *p, Pattern *part, bool is_guarded,
                              const Choice *within)
{
    if (part->element)
        parts(p, part->element, is_guarded, within);
    for (const FieldPattern &f : part->fields)
        if (f.pattern)
            parts(p, f.pattern, is_guarded, within);
    for (uint32_t n = 0; n < part->alternatives.count; n++) {
        Pattern *one = part->alternatives[n];
        const Choice chosen{.of = part, .which = n, .outer = within};
        if (is_reached(p, &chosen, is_guarded))
            parts(p, one, is_guarded, &chosen);
        else
            program.unit.lint(Lint::UnreachablePatterns, one->at,
                              "unreachable pattern");
    }
}

void UnreachedPatterns::arm(Pattern *p, bool is_guarded)
{
    if (is_reached(p, nullptr, is_guarded))
        parts(p, p, is_guarded);
    else
        program.unit.lint(Lint::UnreachablePatterns, p->at,
                          "unreachable pattern");
    if (!is_guarded)
        before.push_back(p);
}

} // namespace

void check_reached(Program &program, const Module &in, Pattern *p,
                   const Matched &matched)
{
    if (program.unit.lint_ranges.empty())
        return;
    UnreachedPatterns unreached(program, in, matched);
    if (matched.is_condition)
        unreached.arm(p, false);
    else
        unreached.parts(p, p, false);
}

void check_reached(Program &program, const Module &in, const List<Arm> &arms,
                   const Matched &matched)
{
    if (program.unit.lint_ranges.empty())
        return;
    UnreachedPatterns unreached(program, in, matched);
    for (const Arm &arm : arms)
        unreached.arm(arm.pattern, arm.guard != nullptr);
}

} // namespace rust

} // extern "C++"
