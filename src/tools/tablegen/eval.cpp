/* Expressions and the !operators. */
#include "tablegen.h"

#include <algorithm>
#include <cctype>
#include <regex>

namespace tablegen
{
namespace
{
Value make_int(int64_t n)
{
    Value v;
    v.kind = Value::integer;
    v.number = n;
    return v;
}

Value make_string(std::string text)
{
    Value v;
    v.kind = Value::string;
    v.text = std::move(text);
    return v;
}

Value make_list(std::vector<Value> elements)
{
    Value v;
    v.kind = Value::list;
    v.elements = std::move(elements);
    return v;
}

bool equal(const Value &a, const Value &b);

bool equal_elements(const std::vector<Value> &a, const std::vector<Value> &b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (!equal(a[i], b[i]))
            return false;
    return true;
}

bool equal(const Value &a, const Value &b)
{
    if (a.kind != b.kind)
        return false;
    switch (a.kind) {
    case Value::unset:
        return true;
    case Value::integer:
        return a.number == b.number;
    case Value::string:
        return a.text == b.text;
    case Value::bits:
        return a.bit_values == b.bit_values;
    case Value::list:
        return equal_elements(a.elements, b.elements);
    case Value::dag:
        return a.names == b.names && equal_elements(a.elements, b.elements);
    case Value::reference:
        return a.record == b.record;
    }
    return false;
}

int64_t integer_of(const Value &v, const char *what)
{
    if (v.kind == Value::integer)
        return v.number;
    if (v.kind == Value::bits) {
        int64_t n = 0;
        for (size_t i = 0; i < v.bit_values.size(); ++i) {
            if (v.bit_values[i] < 0)
                throw Error(std::string(what) + ": an unset bit");
            n |= static_cast<int64_t>(v.bit_values[i]) << i;
        }
        return n;
    }
    throw Error(std::string(what) + " needs an integer");
}

std::string text_of(const Value &v, const char *what)
{
    if (v.kind == Value::string)
        return v.text;
    if (v.kind == Value::integer)
        return std::to_string(v.number);
    if (v.kind == Value::reference)
        return v.record->name;
    throw Error(std::string(what) + " needs a string");
}

const std::vector<Value> &list_of(const Value &v, const char *what)
{
    if (v.kind != Value::list)
        throw Error(std::string(what) + " needs a list");
    return v.elements;
}
} // namespace

struct Evaluator {
    const Database &db;
    Scope *scope;
    const Record *record;

    Value eval(const Expr &e) const
    {
        return db.eval(e, scope, record);
    }

    Value bits_literal(const Expr &e) const
    {
        Value v;
        v.kind = Value::bits;
        bool tagged = false;
        for (size_t i = e.args.size(); i-- > 0;) {
            Value element = eval(*e.args[i]);
            if (element.kind == Value::integer) {
                if (element.number != 0 && element.number != 1)
                    throw Error("a bit must be 0 or 1");
                v.bit_values.push_back(static_cast<int8_t>(element.number));
                v.bit_vars.push_back({});
            } else if (element.kind == Value::unset) {
                v.bit_values.push_back(-1);
                v.bit_vars.push_back({element.text, -1});
                tagged |= !element.text.empty();
            } else if (element.kind == Value::bits) {
                v.bit_values.insert(v.bit_values.end(),
                                    element.bit_values.begin(),
                                    element.bit_values.end());
                for (size_t k = 0; k < element.bit_values.size(); ++k) {
                    VarBit bit;
                    if (k < element.bit_vars.size())
                        bit = element.bit_vars[k];
                    tagged |= !bit.name.empty();
                    v.bit_vars.push_back(std::move(bit));
                }
            } else {
                throw Error("a bits literal holds bits");
            }
        }
        if (!tagged)
            v.bit_vars.clear();
        return v;
    }

    Value slice(const Expr &e) const
    {
        Value base = eval(*e.args[0]);
        if (base.kind == Value::integer) {
            Type wide;
            wide.kind = Type::bits;
            wide.width = 64;
            base = db.convert(std::move(base), wide);
        }
        if (base.kind != Value::bits)
            throw Error("a bit range of something that is not bits");
        Value v;
        v.kind = Value::bits;
        for (unsigned position : db.positions(e.ranges, scope, record)) {
            if (position >= base.bit_values.size())
                throw Error("bit " + std::to_string(position) +
                            " is out of range");
            v.bit_values.push_back(base.bit_values[position]);
            if (position < base.bit_vars.size())
                v.bit_vars.push_back(base.bit_vars[position]);
            else
                v.bit_vars.push_back({});
        }
        bool tagged = false;
        for (const VarBit &bit : v.bit_vars)
            tagged |= !bit.name.empty();
        if (!tagged)
            v.bit_vars.clear();
        return v;
    }

    Value index(const Expr &e) const
    {
        Value base = eval(*e.args[0]);
        const auto &items = list_of(base, "an index");
        std::vector<Value> picked;
        bool single = e.ranges.size() == 1 && !e.ranges[0].end;
        for (const Range &r : e.ranges) {
            int64_t first = integer_of(eval(*r.start), "an index");
            int64_t last = first;
            if (r.end)
                last = integer_of(eval(*r.end), "an index");
            int64_t step = 1;
            if (last < first)
                step = -1;
            for (int64_t i = first;; i += step) {
                if (i < 0 || i >= static_cast<int64_t>(items.size()))
                    throw Error("list index " + std::to_string(i) +
                                " is out of range");
                picked.push_back(items[i]);
                if (i == last)
                    break;
            }
        }
        if (single)
            return picked[0];
        return make_list(std::move(picked));
    }

    Value dag_literal(const Expr &e) const
    {
        Value v;
        v.kind = Value::dag;
        for (const Expr *arg : e.args)
            v.elements.push_back(eval(*arg));
        v.names = e.names;
        return v;
    }

    Value in_child_scope(const std::string &name, Value item,
                         const Expr &body) const
    {
        Scope *child = db.new_scope(scope);
        Binding b;
        b.name = name;
        b.value = std::move(item);
        b.resolved = true;
        child->bindings.push_back(std::move(b));
        return db.eval(body, child, record);
    }

    Value cast(const Expr &e, Value v) const
    {
        const Type &t = *e.type;
        switch (t.kind) {
        case Type::string:
        case Type::code:
            return make_string(text_of(v, "!cast<string>"));
        case Type::integer:
        case Type::bit:
        case Type::bits:
            if (v.kind == Value::string)
                v = make_int(std::stoll(v.text, nullptr, 0));
            return db.convert(std::move(v), t);
        case Type::record: {
            if (v.kind == Value::string) {
                const Record *r = db.find(v.text);
                if (!r)
                    throw Error("!cast: no record named " + v.text);
                Value result;
                result.kind = Value::reference;
                result.record = r;
                v = result;
            }
            if (v.kind == Value::reference && !db.derives(*v.record, t.name))
                throw Error("!cast: " + v.record->name + " is not a " + t.name);
            return v;
        }
        default:
            return v;
        }
    }

    Value range(const std::vector<Value> &a) const
    {
        int64_t first = 0, last = 0, step = 1;
        if (a.size() == 1 && a[0].kind == Value::list) {
            std::vector<Value> out;
            for (size_t i = 0; i < a[0].elements.size(); ++i)
                out.push_back(make_int(static_cast<int64_t>(i)));
            return make_list(std::move(out));
        }
        if (a.size() == 1) {
            last = integer_of(a[0], "!range");
        } else {
            first = integer_of(a[0], "!range");
            last = integer_of(a[1], "!range");
            if (a.size() > 2)
                step = integer_of(a[2], "!range");
        }
        std::vector<Value> out;
        if (step > 0)
            for (int64_t i = first; i < last; i += step)
                out.push_back(make_int(i));
        else if (step < 0)
            for (int64_t i = first; i > last; i += step)
                out.push_back(make_int(i));
        return make_list(std::move(out));
    }

    Value apply(const Expr &e) const
    {
        const std::string &op = e.text;
        const auto &args = e.args;
        auto need = [&](size_t n) {
            if (args.size() != n)
                throw Error("!" + op + " takes " + std::to_string(n) +
                            " arguments");
        };
        if (op == "if") {
            need(3);
            if (integer_of(eval(*args[0]), "!if") != 0)
                return eval(*args[1]);
            return eval(*args[2]);
        }
        if (op == "cond") {
            for (size_t i = 0; i + 1 < args.size(); i += 2)
                if (integer_of(eval(*args[i]), "!cond") != 0)
                    return eval(*args[i + 1]);
            throw Error("!cond: no condition holds");
        }
        if (op == "and") {
            int64_t result = -1;
            for (const Expr *arg : args) {
                result &= integer_of(eval(*arg), "!and");
                if (result == 0)
                    return make_int(0);
            }
            return make_int(result);
        }
        if (op == "or") {
            int64_t result = 0;
            for (const Expr *arg : args) {
                int64_t n = integer_of(eval(*arg), "!or");
                result |= n;
            }
            return make_int(result);
        }
        if (op == "switch") {
            Value subject = eval(*args[0]);
            size_t i = 1;
            for (; i + 1 < args.size(); i += 2)
                if (equal(subject, eval(*args[i])))
                    return eval(*args[i + 1]);
            if (i < args.size())
                return eval(*args[i]);
            throw Error("!switch: no case matches");
        }
        if (op == "foreach") {
            need(3);
            Value seq = eval(*args[1]);
            const std::string &name = args[0]->text;
            if (seq.kind == Value::dag) {
                Value out = seq;
                for (size_t i = 1; i < out.elements.size(); ++i)
                    out.elements[i] =
                        in_child_scope(name, seq.elements[i], *args[2]);
                return out;
            }
            std::vector<Value> out;
            for (const Value &item : list_of(seq, "!foreach"))
                out.push_back(in_child_scope(name, item, *args[2]));
            return make_list(std::move(out));
        }
        if (op == "filter") {
            need(3);
            std::vector<Value> out;
            const std::string &name = args[0]->text;
            Value seq = eval(*args[1]);
            for (const Value &item : list_of(seq, "!filter"))
                if (integer_of(in_child_scope(name, item, *args[2]),
                               "!filter") != 0)
                    out.push_back(item);
            return make_list(std::move(out));
        }
        if (op == "sort") {
            need(3);
            Value seq = eval(*args[1]);
            const std::string &name = args[0]->text;
            std::vector<std::pair<Value, Value>> keyed;
            for (const Value &item : list_of(seq, "!sort"))
                keyed.push_back({in_child_scope(name, item, *args[2]), item});
            std::stable_sort(keyed.begin(), keyed.end(),
                             [](const auto &x, const auto &y) {
                                 if (x.first.kind == Value::string)
                                     return x.first.text < y.first.text;
                                 return x.first.number < y.first.number;
                             });
            std::vector<Value> out;
            for (auto &entry : keyed)
                out.push_back(std::move(entry.second));
            return make_list(std::move(out));
        }
        if (op == "foldl") {
            need(5);
            Value acc = eval(*args[0]);
            Value seq = eval(*args[1]);
            for (const Value &item : list_of(seq, "!foldl")) {
                Scope *child = db.new_scope(scope);
                Binding a;
                a.name = args[2]->text;
                a.value = acc;
                a.resolved = true;
                Binding b;
                b.name = args[3]->text;
                b.value = item;
                b.resolved = true;
                child->bindings.push_back(std::move(a));
                child->bindings.push_back(std::move(b));
                acc = db.eval(*args[4], child, record);
            }
            return acc;
        }
        if (op == "isa") {
            need(1);
            Value v = eval(*args[0]);
            bool yes = v.kind == Value::reference && e.type &&
                       db.derives(*v.record, e.type->name);
            return make_int(yes);
        }
        if (op == "exists") {
            need(1);
            Value v = eval(*args[0]);
            const Record *r = db.find(text_of(v, "!exists"));
            bool yes = r && (!e.type || db.derives(*r, e.type->name));
            return make_int(yes);
        }
        if (op == "range_inclusive") {
            Value a = eval(*args[0]);
            Value b = eval(*args[1]);
            int64_t first = integer_of(a, "a range");
            int64_t last = integer_of(b, "a range");
            std::vector<Value> out;
            if (first <= last)
                for (int64_t i = first; i <= last; ++i)
                    out.push_back(make_int(i));
            else
                for (int64_t i = first; i >= last; --i)
                    out.push_back(make_int(i));
            return make_list(std::move(out));
        }
        std::vector<Value> a;
        for (const Expr *arg : args)
            a.push_back(eval(*arg));
        auto int_at = [&](size_t i) { return integer_of(a.at(i), op.c_str()); };
        if (op == "add" || op == "mul" || op == "xor") {
            int64_t result = 0;
            if (op == "mul")
                result = 1;
            for (size_t i = 0; i < a.size(); ++i) {
                if (op == "add")
                    result += int_at(i);
                else if (op == "mul")
                    result *= int_at(i);
                else
                    result ^= int_at(i);
            }
            return make_int(result);
        }
        if (op == "sub") {
            need(2);
            return make_int(int_at(0) - int_at(1));
        }
        if (op == "div") {
            need(2);
            if (int_at(1) == 0)
                throw Error("!div by zero");
            return make_int(int_at(0) / int_at(1));
        }
        if (op == "shl") {
            need(2);
            return make_int(static_cast<int64_t>(
                static_cast<uint64_t>(int_at(0)) << int_at(1)));
        }
        if (op == "srl") {
            need(2);
            return make_int(static_cast<int64_t>(
                static_cast<uint64_t>(int_at(0)) >> int_at(1)));
        }
        if (op == "sra") {
            need(2);
            return make_int(int_at(0) >> int_at(1));
        }
        if (op == "not") {
            need(1);
            return make_int(int_at(0) == 0);
        }
        if (op == "logtwo") {
            need(1);
            int64_t n = int_at(0);
            int64_t r = -1;
            while (n > 0) {
                n >>= 1;
                ++r;
            }
            return make_int(r);
        }
        if (op == "eq" || op == "ne") {
            need(2);
            bool same = equal(a[0], a[1]);
            if (a[0].kind == Value::bits || a[1].kind == Value::bits)
                same = a[0].kind != Value::unset && a[1].kind != Value::unset &&
                       integer_of(a[0], "!eq") == integer_of(a[1], "!eq");
            return make_int(same == (op == "eq"));
        }
        if (op == "lt" || op == "le" || op == "gt" || op == "ge") {
            need(2);
            int order = 0;
            if (a[0].kind == Value::string) {
                order = a[0].text.compare(text_of(a[1], "a comparison"));
            } else {
                int64_t x = int_at(0), y = int_at(1);
                if (x < y)
                    order = -1;
                else if (x > y)
                    order = 1;
            }
            bool result = false;
            if (op == "lt")
                result = order < 0;
            else if (op == "le")
                result = order <= 0;
            else if (op == "gt")
                result = order > 0;
            else
                result = order >= 0;
            return make_int(result);
        }
        if (op == "strconcat") {
            std::string out;
            for (const Value &v : a)
                out += text_of(v, "!strconcat");
            return make_string(std::move(out));
        }
        if (op == "tolower" || op == "toupper") {
            need(1);
            std::string s = text_of(a[0], "a case change");
            for (char &c : s) {
                if (op == "tolower")
                    c = static_cast<char>(
                        std::tolower(static_cast<unsigned char>(c)));
                else
                    c = static_cast<char>(
                        std::toupper(static_cast<unsigned char>(c)));
            }
            return make_string(std::move(s));
        }
        if (op == "substr") {
            std::string s = text_of(a.at(0), "!substr");
            int64_t start = int_at(1);
            int64_t length = static_cast<int64_t>(s.size());
            if (a.size() > 2)
                length = int_at(2);
            if (start < 0 || start > static_cast<int64_t>(s.size()))
                throw Error("!substr: start out of range");
            return make_string(s.substr(start, length));
        }
        if (op == "find") {
            std::string s = text_of(a.at(0), "!find");
            std::string sub = text_of(a.at(1), "!find");
            size_t from = 0;
            if (a.size() > 2)
                from = static_cast<size_t>(int_at(2));
            auto at = s.find(sub, from);
            if (at == std::string::npos)
                return make_int(-1);
            return make_int(static_cast<int64_t>(at));
        }
        if (op == "subst") {
            need(3);
            std::string from = text_of(a[0], "!subst");
            std::string to = text_of(a[1], "!subst");
            std::string in = text_of(a[2], "!subst");
            std::string out;
            size_t i = 0;
            while (!from.empty() && i < in.size()) {
                if (in.compare(i, from.size(), from) == 0) {
                    out += to;
                    i += from.size();
                } else {
                    out += in[i++];
                }
            }
            if (from.empty())
                out = in;
            else
                out += in.substr(std::min(i, in.size()));
            if (a[2].kind == Value::reference) {
                const Record *r = db.find(out);
                if (r) {
                    Value v;
                    v.kind = Value::reference;
                    v.record = r;
                    return v;
                }
            }
            return make_string(std::move(out));
        }
        if (op == "interleave") {
            need(2);
            std::string out;
            std::string sep = text_of(a[1], "!interleave");
            const auto &items = list_of(a[0], "!interleave");
            for (size_t i = 0; i < items.size(); ++i) {
                if (i)
                    out += sep;
                out += text_of(items[i], "!interleave");
            }
            return make_string(std::move(out));
        }
        if (op == "size") {
            need(1);
            if (a[0].kind == Value::string)
                return make_int(static_cast<int64_t>(a[0].text.size()));
            return make_int(
                static_cast<int64_t>(list_of(a[0], "!size").size()));
        }
        if (op == "empty") {
            need(1);
            if (a[0].kind == Value::string)
                return make_int(a[0].text.empty());
            return make_int(list_of(a[0], "!empty").empty());
        }
        if (op == "initialized") {
            need(1);
            return make_int(a[0].kind != Value::unset);
        }
        if (op == "listconcat") {
            std::vector<Value> out;
            for (const Value &v : a) {
                const auto &items = list_of(v, "!listconcat");
                out.insert(out.end(), items.begin(), items.end());
            }
            return make_list(std::move(out));
        }
        if (op == "listflatten") {
            need(1);
            std::vector<Value> out;
            for (const Value &v : list_of(a[0], "!listflatten")) {
                if (v.kind == Value::list)
                    out.insert(out.end(), v.elements.begin(), v.elements.end());
                else
                    out.push_back(v);
            }
            return make_list(std::move(out));
        }
        if (op == "listsplat") {
            need(2);
            return make_list(
                std::vector<Value>(static_cast<size_t>(int_at(1)), a[0]));
        }
        if (op == "listremove") {
            need(2);
            std::vector<Value> out;
            for (const Value &v : list_of(a[0], "!listremove")) {
                bool drop = false;
                for (const Value &w : list_of(a[1], "!listremove"))
                    drop |= equal(v, w);
                if (!drop)
                    out.push_back(v);
            }
            return make_list(std::move(out));
        }
        if (op == "head" || op == "tail") {
            need(1);
            const auto &items = list_of(a[0], "!head");
            if (items.empty())
                throw Error("!" + op + " of an empty list");
            if (op == "head")
                return items.front();
            return make_list(
                std::vector<Value>(items.begin() + 1, items.end()));
        }
        if (op == "range")
            return range(a);
        if (op == "cast") {
            need(1);
            return cast(e, a[0]);
        }
        if (op == "getdagop" || op == "getop") {
            need(1);
            if (a[0].kind != Value::dag)
                throw Error("!getdagop needs a dag");
            return a[0].elements[0];
        }
        if (op == "setdagop" || op == "setop") {
            need(2);
            Value d = a[0];
            d.elements[0] = a[1];
            return d;
        }
        if (op == "getdagarg") {
            need(2);
            if (a[0].kind != Value::dag)
                throw Error("!getdagarg needs a dag");
            if (a[1].kind == Value::integer)
                return a[0].elements.at(static_cast<size_t>(a[1].number) + 1);
            for (size_t i = 1; i < a[0].elements.size(); ++i)
                if (a[0].names[i] == a[1].text)
                    return a[0].elements[i];
            return Value();
        }
        if (op == "dag") {
            need(3);
            Value d;
            d.kind = Value::dag;
            d.elements.push_back(a[0]);
            d.names.push_back("");
            const auto &items =
                a[1].kind == Value::list ? a[1].elements : std::vector<Value>{};
            for (size_t i = 0; i < items.size(); ++i) {
                d.elements.push_back(items[i]);
                std::string name;
                if (a[2].kind == Value::list && i < a[2].elements.size() &&
                    a[2].elements[i].kind == Value::string)
                    name = a[2].elements[i].text;
                d.names.push_back(name);
            }
            return d;
        }
        if (op == "con") {
            Value d = a.at(0);
            for (size_t i = 1; i < a.size(); ++i) {
                d.elements.insert(d.elements.end(), a[i].elements.begin() + 1,
                                  a[i].elements.end());
                d.names.insert(d.names.end(), a[i].names.begin() + 1,
                               a[i].names.end());
            }
            return d;
        }
        throw Error("unsupported operator !" + op);
    }
};

Value Database::eval(const Expr &e, Scope *scope, const Record *record) const
{
    Evaluator ev{*this, scope, record};
    switch (e.kind) {
    case Expr::unset:
        return Value();
    case Expr::integer: {
        if (e.width == 0)
            return make_int(e.number);
        Type wide;
        wide.kind = Type::bits;
        wide.width = e.width;
        return convert(make_int(e.number), wide);
    }
    case Expr::string:
    case Expr::code:
        return make_string(e.text);
    case Expr::var:
        if (e.number == 1) {
            /* the top-level scope's defvars do not count: `def FFR` is FFR */
            for (Scope *s = scope; s && !s->file_level && s != root;
                 s = s->parent)
                for (size_t i = s->bindings.size(); i-- > 0;)
                    if (s->bindings[i].name == e.text)
                        return resolve_binding(s, i, record);
            return make_string(e.text);
        }
        if (e.number == 2) {
            /* the right side of #: a variable if there is one, else its text */
            Value found;
            if (try_lookup(e.text, scope, record, found))
                return found;
            return make_string(e.text);
        }
        return lookup(e.text, scope, record);
    case Expr::bits:
        return ev.bits_literal(e);
    case Expr::list: {
        std::vector<Value> items;
        items.reserve(e.args.size());
        for (const Expr *arg : e.args)
            items.push_back(eval(*arg, scope, record));
        Value list = make_list(std::move(items));
        if (e.type)
            return list;
        return list;
    }
    case Expr::dag:
        return ev.dag_literal(e);
    case Expr::op:
        return ev.apply(e);
    case Expr::slice:
        return ev.slice(e);
    case Expr::index:
        return ev.index(e);
    case Expr::field: {
        Value base = eval(*e.args[0], scope, record);
        if (base.kind != Value::reference)
            throw Error("field " + e.text +
                        " of something that is not a record");
        return field(*base.record, e.text);
    }
    case Expr::paste: {
        Value a = eval(*e.args[0], scope, record);
        Value b = eval(*e.args[1], scope, record);
        if (a.kind == Value::list && b.kind == Value::list) {
            a.elements.insert(a.elements.end(), b.elements.begin(),
                              b.elements.end());
            return a;
        }
        return make_string(text_of(a, "#") + text_of(b, "#"));
    }
    case Expr::instance: {
        /* Class<args> as a value: an anonymous record */
        const ClassDef *cls = find_class(e.text);
        if (!cls)
            throw Error("unknown class " + e.text);
        Record &r = record_store.emplace_back();
        r.index = order.size();
        r.name = "anonymous_" + std::to_string(anonymous_count++);
        r.anonymous = true;
        r.location = cls->location;
        const_cast<Database *>(this)->inherit(r, *cls, e.args, e.names, scope,
                                              record);
        by_name[r.name] = &r;
        order.push_back(&r);
        Value v;
        v.kind = Value::reference;
        v.record = &r;
        return v;
    }
    }
    throw Error("bad expression");
}

} // namespace tablegen
