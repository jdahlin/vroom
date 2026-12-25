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
#include <algorithm>

#include "checker.h"

namespace rust
{

/* null: matches anything */
using Row = List<Pattern *>;

class CoverageSearch
{
  public:
    explicit CoverageSearch(Program &of) : program(of)
    {
    }
    /* some value of the columns' types is in none of the rows */
    bool misses(const OwnedArray<Row> &unexpanded, List<Type *> columns);
    bool is_too_large() const
    {
        return steps > most_steps;
    }
    const Variant *missing = nullptr;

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
    static Type *looked_through(const OwnedArray<Row> &rows, Type *t);
    void expand(Row row, OwnedArray<Row> &out);
    Row tail_after(Row row, const Pattern *head, uint32_t fields);
    bool misses_variant(const OwnedArray<Row> &rows, List<Type *> columns,
                        const Variant *v);
    bool misses_number(const OwnedArray<Row> &rows, List<Type *> columns);
    bool misses_length(const OwnedArray<Row> &rows, List<Type *> columns);
    /* no value of t can be made: one of its parts is `!` or an enum without
       variants */
    bool is_uninhabited(Type *t);
    bool are_uninhabited(Type *t, const Variant &v);
    bool misses_rest(const OwnedArray<Row> &rows, List<Type *> columns);

    Program &program;
    uint32_t steps = 0;
    uint32_t depth = 0, type_depth = 0;
};

bool CoverageSearch::are_uninhabited(Type *t, const Variant &v)
{
    bool found = false;
    for (uint32_t i = 0; i < v.fields.count && !found; i++)
        found = is_uninhabited(program.field_type(t, v, i));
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
        found = true;
        for (const Variant &v : t->adt->variants)
            found = found && are_uninhabited(t, v);
    }
    type_depth--;
    return found;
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

Type *CoverageSearch::looked_through(const OwnedArray<Row> &rows, Type *t)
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
            return looked_through(TypeTable::known(inner));
    }
    return looked_through(t);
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
        fields.append(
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
    Row made = program.unit.pool.list(row.items, row.count);
    made[0] = head;
    if (!head || head->kind != Pattern::Kind::Or) {
        out.append(made);
        return;
    }
    for (Pattern *alternative : head->alternatives) {
        made[0] = alternative;
        expand(made, out);
    }
}

/* the fields head has patterns for, then the row after it */
Row CoverageSearch::tail_after(Row row, const Pattern *head, uint32_t fields)
{
    OwnedArray<Pattern *> made;
    for (uint32_t i = 0; i < fields; i++)
        made.append(nullptr);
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
        made.append(row[i]);
    return program.unit.pool.list(made);
}

/* v: the constructor; null: a tuple's */
bool CoverageSearch::misses_variant(const OwnedArray<Row> &rows,
                                    List<Type *> columns, const Variant *v)
{
    Type *t = looked_through(columns[0]);
    OwnedArray<Type *> fields;
    if (v) {
        for (uint32_t i = 0; i < v->fields.count; i++)
            fields.append(program.field_type(t, *v, i));
    } else {
        for (Type *element : t->arguments)
            fields.append(element);
    }
    auto count = fields.size();
    for (uint32_t i = 1; i < columns.count; i++)
        fields.append(columns[i]);
    OwnedArray<Row> left;
    for (Row row : rows)
        if (!row[0] || !v || row[0]->variant == v)
            left.append(tail_after(row, row[0], count));
    return misses(left, program.unit.pool.list(fields));
}

/* only the rows that match anything here */
bool CoverageSearch::misses_rest(const OwnedArray<Row> &rows,
                                 List<Type *> columns)
{
    OwnedArray<Row> left;
    for (Row row : rows)
        if (!row[0])
            left.append({.items = row.items + 1, .count = row.count - 1});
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
                                   List<Type *> columns)
{
    Type *t = looked_through(columns[0]);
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
        OwnedArray<Type *> fields;
        for (uint32_t i = 0; i < length; i++)
            fields.append(t->element);
        for (uint32_t i = 1; i < columns.count; i++)
            fields.append(columns[i]);
        OwnedArray<Row> left;
        for (Row row : rows) {
            const Pattern *head = row[0];
            if (!head || length_of(*head) == length ||
                (head->has_rest && length_of(*head) < length))
                left.append(tail_after(row, head, length));
        }
        if (misses(left, program.unit.pool.list(fields)))
            return true;
        if (is_too_large())
            return false;
    }
    return false;
}

bool CoverageSearch::misses_number(const OwnedArray<Row> &rows,
                                   List<Type *> columns)
{
    Type *t = looked_through(columns[0]);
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
    starts.append(first);
    if (t->is(Type::Kind::Character)) {
        /* (the surrogates, which are no characters) */
        starts.append(0xd800);
        starts.append(0xe000);
    }
    for (Row row : rows) {
        if (!row[0])
            continue;
        starts.append(row[0]->low ^ bias);
        if ((row[0]->high ^ bias) != last)
            starts.append((row[0]->high ^ bias) + 1);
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
                left.append({.items = row.items + 1, .count = row.count - 1});
        if (misses(left,
                   {.items = columns.items + 1, .count = columns.count - 1}))
            return true;
    }
    return false;
}

bool CoverageSearch::misses(const OwnedArray<Row> &unexpanded,
                            List<Type *> columns)
{
    if (!columns.count)
        return unexpanded.empty();
    if (is_too_large())
        return false;
    steps++;
    OwnedArray<Row> rows;
    bool tells_apart = false;
    for (Row row : unexpanded)
        expand(row, rows);
    for (Row row : rows)
        tells_apart = tells_apart || row[0];
    Type *t = looked_through(unexpanded, columns[0]);
    columns = program.unit.pool.list(columns.items, columns.count);
    columns[0] = t;
    bool is_top = depth == 0;
    /* (no list of b"..." alone has every slice) */
    bool are_bytes = t->is(Type::Kind::Slice);
    for (Row row : rows)
        are_bytes = are_bytes && (!row[0] || is_bytes(*row[0]));
    if (!tells_apart || are_bytes)
        return misses_rest(rows, columns) && !is_uninhabited(t);
    for (Row row : rows)
        if (row[0] && is_bytes(*row[0]))
            row[0] = bytes_pattern(program.unit, *row[0]);
    depth++;
    bool found = false;
    switch (t->kind) {
    case Type::Kind::Adt:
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
        found = misses_rest(rows, columns);
        break;
    }
    depth--;
    return found;
}

Coverage patterns_cover(Program &program, const OwnedArray<Pattern *> &patterns,
                        Type *type, const Variant *&missing)
{
    CoverageSearch search(program);
    OwnedArray<Row> rows;
    for (Pattern *p : patterns)
        rows.append(program.unit.pool.list(&p, 1));
    bool misses = search.misses(rows, {.items = &type, .count = 1});
    if (search.is_too_large())
        return Coverage::TooLarge;
    if (!misses)
        return Coverage::All;
    missing = search.missing;
    return Coverage::Missing;
}

} // namespace rust
