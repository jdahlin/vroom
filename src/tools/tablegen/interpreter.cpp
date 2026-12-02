/* Execution of statements (def, defm, let, foreach, defvar, defset) and the
 * lazy resolution of record fields. */
#include "tablegen.h"

#include <algorithm>

namespace tablegen
{
namespace
{
bool mentions_name(const Expr &e)
{
    if (e.kind == Expr::var && e.text == "NAME")
        return true;
    for (const Expr *arg : e.args)
        if (arg && mentions_name(*arg))
            return true;
    return false;
}

void bind_thunk(Scope *scope, const std::string &name, const Expr *expr,
                Scope *where, const Type *type, const Record *context)
{
    Binding b;
    b.name = name;
    b.expr = expr;
    b.scope = where;
    b.type = type;
    b.context = context;
    scope->bindings.push_back(std::move(b));
}

void bind_value(Scope *scope, const std::string &name, Value value)
{
    Binding b;
    b.name = name;
    b.value = std::move(value);
    b.resolved = true;
    scope->bindings.push_back(std::move(b));
}

Value string_value(std::string text)
{
    Value v;
    v.kind = Value::string;
    v.text = std::move(text);
    return v;
}
} // namespace

Database::Database() = default;
Database::~Database() = default;

Scope *Database::new_scope(Scope *parent) const
{
    Scope &s = scopes.emplace_back();
    s.parent = parent;
    if (parent)
        s.time = parent->time;
    return &s;
}

const Record *Database::find(const std::string &name) const
{
    auto it = by_name.find(name);
    if (it == by_name.end())
        return nullptr;
    return it->second;
}

const ClassDef *Database::find_class(const std::string &name) const
{
    auto it = classes.find(name);
    if (it == classes.end())
        return nullptr;
    return it->second;
}

bool Database::derives(const Record &record, std::string_view class_name) const
{
    for (const ClassDef *cls : record.classes)
        if (cls->name == class_name)
            return true;
    return false;
}

void Database::run(const std::vector<const Stmt *> &list, ExecContext &context)
{
    for (const Stmt *statement : list)
        execute(*statement, context);
}

void Database::execute(const Stmt &s, ExecContext &context)
{
    try {
        switch (s.kind) {
        case Stmt::def:
            define(s, context);
            return;
        case Stmt::defm:
            define_multiclass(s, context);
            return;
        case Stmt::let: {
            ExecContext inner = context;
            inner.scope =
                new_scope(context.scope); /* defvars stay in the block */
            for (const LetBinding &binding : s.lets) {
                LetFrame &frame = let_frames.emplace_back();
                frame.outer = inner.lets;
                frame.binding = binding;
                frame.scope = inner.scope;
                inner.lets = &frame;
            }
            run(s.block, inner);
            return;
        }
        case Stmt::foreach: {
            Value items = eval(*s.list, context.scope, nullptr);
            if (items.kind != Value::list)
                throw Error("foreach needs a list");
            for (const Value &item : items.elements) {
                ExecContext inner = context;
                inner.scope = new_scope(context.scope);
                bind_value(inner.scope, s.variable, item);
                run(s.block, inner);
            }
            return;
        }
        case Stmt::include: {
            ExecContext inner = context;
            inner.scope = new_scope(context.scope);
            inner.scope->file_level = true;
            run(s.block, inner);
            return;
        }
        case Stmt::classdef:
            /* the let blocks around a class apply to its fields, as to a def's */
            const_cast<ClassDef *>(s.body)->lets = context.lets;
            const_cast<ClassDef *>(s.body)->scope = context.scope;
            const_cast<ClassDef *>(s.body)->time = order.size();
            return;
        case Stmt::multiclassdef:
            const_cast<MultiClass *>(s.multiclass)->scope = context.scope;
            const_cast<MultiClass *>(s.multiclass)->time = order.size();
            const_cast<MultiClass *>(s.multiclass)->lets = context.lets;
            return;
        case Stmt::conditional: {
            Value condition = eval(*s.list, context.scope, nullptr);
            if (condition.kind != Value::integer)
                throw Error("an if condition must be an integer");
            ExecContext inner = context;
            inner.scope = new_scope(context.scope);
            if (condition.number != 0)
                run(s.block, inner);
            else
                run(s.other, inner);
            return;
        }
        case Stmt::defvar:
            /* a file's top-level defvar is global, as llvm-tblgen's
             * extra globals: records of the same name win over it */
            if (context.scope->file_level)
                bind_value(root, s.variable,
                           eval(*s.list, context.scope, nullptr));
            else
                bind_value(context.scope, s.variable,
                           eval(*s.list, context.scope, nullptr));
            return;
        case Stmt::defset: {
            std::vector<Value> collected;
            defsets.push_back({s.type, &collected});
            run(s.block, context);
            defsets.pop_back();
            Value list;
            list.kind = Value::list;
            list.elements = std::move(collected);
            /* a defset's list is global, as the records are */
            bind_value(root, s.variable, std::move(list));
            return;
        }
        }
    } catch (const Error &e) {
        std::string what = e.what();
        std::string where = "line " + std::to_string(s.line);
        if (s.file)
            where = *s.file + ":" + std::to_string(s.line);
        throw Error(where + ": " + what);
    }
}

/* the lets around a multiclass's definition, then those around the defm
 * (which win): `added` is copied on top of `base` */
const LetFrame *Database::combine_lets(const LetFrame *base,
                                       const LetFrame *added)
{
    if (!base)
        return added;
    if (!added)
        return base;
    std::vector<const LetFrame *> frames;
    for (const LetFrame *f = added; f; f = f->outer)
        frames.push_back(f);
    const LetFrame *chain = base;
    for (size_t i = frames.size(); i-- > 0;) {
        LetFrame &copy = let_frames.emplace_back(*frames[i]);
        copy.outer = chain;
        chain = &copy;
    }
    return chain;
}

std::string Database::record_name(const Expr *name, ExecContext &context)
{
    if (!name) {
        std::string anonymous =
            "anonymous_" + std::to_string(anonymous_count++);
        if (context.in_multiclass)
            return context.prefix + anonymous;
        return anonymous;
    }
    Value value = eval(*name, context.scope, nullptr);
    std::string text;
    if (value.kind == Value::string)
        text = value.text;
    else if (value.kind == Value::integer)
        text = std::to_string(value.number);
    else
        throw Error("a record name must be a string (value kind " +
                    std::to_string(value.kind) + ", expression kind " +
                    std::to_string(name->kind) + " " + name->text + ")");
    if (context.in_multiclass && !mentions_name(*name))
        return context.prefix + text;
    return text;
}

/* the argument for each parameter: by position, then by name */
static std::vector<const Expr *> arrange_arguments(
    const std::vector<Param> &params, const std::vector<const Expr *> &args,
    const std::vector<std::string> &names, const std::string &what)
{
    std::vector<const Expr *> result(params.size(), nullptr);
    for (size_t i = 0; i < args.size(); ++i) {
        size_t at = i;
        if (i < names.size() && !names[i].empty()) {
            at = params.size();
            for (size_t k = 0; k < params.size(); ++k)
                if (params[k].name == names[i])
                    at = k;
        }
        if (at >= params.size())
            throw Error("too many or unknown template arguments for " + what);
        result[at] = args[i];
    }
    return result;
}

void Database::inherit(Record &record, const ClassDef &cls,
                       const std::vector<const Expr *> &args,
                       const std::vector<std::string> &names,
                       Scope *argument_scope, const Record *context)
{
    auto given =
        arrange_arguments(cls.params, args, names, "class " + cls.name);
    Scope *s = new_scope(cls.scope);
    if (!cls.scope)
        s->parent = root;
    s->time = cls.time;
    bind_value(s, "NAME", string_value(record.name));
    for (size_t i = 0; i < cls.params.size(); ++i) {
        const Param &p = cls.params[i];
        if (given[i])
            bind_thunk(s, p.name, given[i], argument_scope, p.type, context);
        else if (p.fallback)
            bind_thunk(s, p.name, p.fallback, s, p.type, &record);
        else
            throw Error("missing template argument " + p.name + " of class " +
                        cls.name);
    }
    for (const FieldStmt &f : cls.fields)
        if (f.kind == FieldStmt::defvar)
            bind_thunk(s, f.name, f.value, s, nullptr, &record);
    for (const ParentRef &parent : cls.parents)
        inherit(record, *parent.cls, parent.args, parent.names, s, &record);
    if (std::find(record.classes.begin(), record.classes.end(), &cls) ==
        record.classes.end())
        record.classes.push_back(&cls);
    record.layers.push_back({&cls, s});
}

void Database::define(const Stmt &s, ExecContext &context)
{
    std::string name = record_name(s.name, context);
    if (by_name.contains(name))
        throw Error("record " + name + " is defined twice");
    Record &record = record_store.emplace_back();
    record.name = name;
    record.lets = context.lets;
    record.site_lets = context.site_lets;
    record.location = s.body->location;
    record.anonymous = s.name == nullptr;
    Scope *own = new_scope(context.scope);
    own->time = order.size();
    record.index = order.size();
    if (!context.in_multiclass)
        bind_value(own, "NAME", string_value(name));
    for (const ParentRef &parent : s.body->parents)
        inherit(record, *parent.cls, parent.args, parent.names, own, &record);
    for (const FieldStmt &f : s.body->fields)
        if (f.kind == FieldStmt::defvar)
            bind_thunk(own, f.name, f.value, own, nullptr, &record);
    record.own = record.layers.size();
    record.layers.push_back({s.body, own});
    for (const auto &[parent, where] : context.extra)
        inherit(record, *parent->cls, parent->args, parent->names, where,
                &record);
    by_name[name] = &record;
    order.push_back(&record);
    for (auto &[type, values] : defsets) {
        bool wanted = true;
        if (type && type->kind == Type::list && type->element &&
            type->element->kind == Type::record)
            wanted = derives(record, type->element->name);
        if (wanted) {
            Value v;
            v.kind = Value::reference;
            v.record = &record;
            values->push_back(std::move(v));
        }
    }
}

void Database::define_multiclass(const Stmt &s, ExecContext &context)
{
    std::string name;
    if (s.name)
        name = record_name(s.name, context);
    else
        name = record_name(nullptr, context);
    /* the classes of this defm apply before those of an enclosing defm,
     * which therefore win */
    ExecContext inner = context;
    inner.extra.clear();
    for (const ParentRef &parent : s.parents) {
        if (classes.contains(parent.name) &&
            !multiclasses.contains(parent.name)) {
            ParentRef &resolved = const_cast<ParentRef &>(parent);
            resolved.cls = classes[parent.name];
            inner.extra.push_back({&parent, context.scope});
        }
    }
    inner.extra.insert(inner.extra.end(), context.extra.begin(),
                       context.extra.end());
    for (const ParentRef &parent : s.parents) {
        if (multiclasses.contains(parent.name))
            instantiate_multiclass(parent, name, inner, context.scope,
                                   std::to_string(s.line));
    }
}

void Database::instantiate_multiclass(const ParentRef &parent,
                                      const std::string &name,
                                      ExecContext &context,
                                      Scope *argument_scope,
                                      const std::string &location)
{
    auto it = multiclasses.find(parent.name);
    if (it == multiclasses.end())
        throw Error("line " + location + ": unknown multiclass " + parent.name);
    const MultiClass &mc = *it->second;
    auto given = arrange_arguments(mc.params, parent.args, parent.names,
                                   "multiclass " + mc.name);
    Scope *s = new_scope(mc.scope);
    if (!mc.scope)
        s->parent = root;
    s->time = mc.time;
    bind_value(s, "NAME", string_value(name));
    for (size_t i = 0; i < mc.params.size(); ++i) {
        const Param &p = mc.params[i];
        if (given[i])
            bind_thunk(s, p.name, given[i], argument_scope, p.type, nullptr);
        else if (p.fallback)
            bind_thunk(s, p.name, p.fallback, s, p.type, nullptr);
        else
            throw Error("missing template argument " + p.name +
                        " of multiclass " + mc.name);
    }
    for (const ParentRef &base : mc.parents)
        instantiate_multiclass(base, name, context, s, location);
    ExecContext inner;
    inner.scope = s;
    inner.lets = mc.lets;
    inner.site_lets = combine_lets(context.lets, context.site_lets);
    inner.extra = context.extra;
    inner.in_multiclass = true;
    inner.prefix = name;
    run(mc.body, inner);
}

/* ------------------------------------------------------------------ fields */

std::vector<unsigned> Database::positions(const std::vector<Range> &ranges,
                                          Scope *scope,
                                          const Record *record) const
{
    std::vector<unsigned> result;
    for (const Range &r : ranges) {
        Value start = eval(*r.start, scope, record);
        if (start.kind != Value::integer)
            throw Error("a bit index must be an integer");
        int64_t first = start.number;
        int64_t last = first;
        if (r.end) {
            Value end = eval(*r.end, scope, record);
            if (end.kind != Value::integer)
                throw Error("a bit index must be an integer");
            last = end.number;
        }
        if (first >= last) {
            for (int64_t i = first; i >= last; --i)
                result.push_back(static_cast<unsigned>(i));
        } else {
            for (int64_t i = first; i <= last; ++i)
                result.push_back(static_cast<unsigned>(i));
        }
    }
    std::reverse(result.begin(), result.end());
    return result;
}

Value Database::convert(Value value, const Type &type) const
{
    switch (type.kind) {
    case Type::bit:
        if (value.kind == Value::bits && value.bit_values.size() == 1) {
            if (value.bit_values[0] < 0) {
                value = Value();
            } else {
                int64_t bit = value.bit_values[0];
                value = Value();
                value.kind = Value::integer;
                value.number = bit;
            }
        }
        return value;
    case Type::integer:
        if (value.kind == Value::bits) {
            int64_t n = 0;
            for (size_t i = 0; i < value.bit_values.size(); ++i) {
                if (value.bit_values[i] < 0)
                    return Value();
                n |= static_cast<int64_t>(value.bit_values[i]) << i;
            }
            Value v;
            v.kind = Value::integer;
            v.number = n;
            return v;
        }
        return value;
    case Type::bits:
        if (value.kind == Value::integer) {
            Value v;
            v.kind = Value::bits;
            for (unsigned i = 0; i < type.width; ++i) {
                int8_t bit = 0;
                if (i < 64)
                    bit = static_cast<int8_t>((value.number >> i) & 1);
                v.bit_values.push_back(bit);
            }
            return v;
        }
        if (value.kind == Value::unset) {
            Value v;
            v.kind = Value::bits;
            v.bit_values.assign(type.width, -1);
            return v;
        }
        if (value.kind == Value::bits && value.bit_values.size() < type.width)
            value.bit_values.resize(type.width, 0);
        return value;
    case Type::list:
        if (value.kind == Value::list && type.element) {
            for (Value &element : value.elements)
                element = convert(std::move(element), *type.element);
        }
        return value;
    default:
        return value;
    }
}

Value Database::resolve_binding(Scope *scope, size_t index,
                                const Record *record) const
{
    Binding &b = scope->bindings[index];
    if (b.resolved)
        return b.value;
    if (b.active)
        throw Error("recursive reference to " + b.name);
    b.active = true;
    const Expr *expr = b.expr;
    Scope *where = b.scope;
    const Type *type = b.type;
    const Record *context = b.context;
    if (!context)
        context = record;
    Value v = eval(*expr, where, context);
    if (type)
        v = convert(std::move(v), *type);
    Binding &again = scope->bindings[index];
    again.active = false;
    again.value = v;
    again.resolved = true;
    return v;
}

Value Database::lookup(const std::string &name, Scope *scope,
                       const Record *record) const
{
    Value result;
    if (!try_lookup(name, scope, record, result)) {
        std::string chain;
        for (Scope *s = scope; s; s = s->parent) {
            if (s->file_level)
                chain += "F";
            else
                chain += "s";
            chain += "(" + std::to_string(s->bindings.size());
            for (size_t k = 0; k < s->bindings.size() && k < 3; ++k)
                chain += "," + s->bindings[k].name;
            chain += ")";
        }
        throw Error("unknown variable " + name + " (scopes " + chain + ")");
    }
    return result;
}

bool Database::try_lookup(const std::string &name, Scope *scope,
                          const Record *record, Value &result) const
{
    size_t time = SIZE_MAX;
    for (Scope *s = scope; s; s = s->parent) {
        if (time == SIZE_MAX)
            time = s->time;
        if (s == root)
            break;
        for (size_t i = s->bindings.size(); i-- > 0;)
            if (s->bindings[i].name == name) {
                result = resolve_binding(s, i, record);
                return true;
            }
    }
    if (record && has_field(*record, name)) {
        Value v = field(*record, name);
        if (v.kind == Value::unset)
            v.text = name; /* a use of an unset field: bits literals tag it */
        /* an unset bit of a field stands for that bit of the field */
        if (v.kind == Value::bits) {
            bool any = false;
            v.bit_vars.resize(v.bit_values.size());
            for (size_t k = 0; k < v.bit_values.size(); ++k) {
                if (v.bit_values[k] < 0 && v.bit_vars[k].name.empty()) {
                    v.bit_vars[k] = {name, static_cast<int>(k)};
                    any = true;
                }
                any |= !v.bit_vars[k].name.empty();
            }
            if (!any)
                v.bit_vars.clear();
        }
        result = std::move(v);
        return true;
    }
    /* a record made before this site, else a top-level defvar or defset */
    auto it = by_name.find(name);
    if (it != by_name.end() && it->second->index < time) {
        result = Value();
        result.kind = Value::reference;
        result.record = it->second;
        return true;
    }
    for (size_t k = root->bindings.size(); k-- > 0;) {
        if (root->bindings[k].name == name) {
            result = resolve_binding(root, k, record);
            return true;
        }
    }
    if (it != by_name.end()) {
        result = Value();
        result.kind = Value::reference;
        result.record = it->second;
        return true;
    }
    return false;
}

bool Database::has_field(const Record &record, const std::string &name) const
{
    for (const Layer &layer : record.layers) {
        auto it = layer.cls->index.find(name);
        if (it == layer.cls->index.end())
            continue;
        for (unsigned i : it->second)
            if (layer.cls->fields[i].kind == FieldStmt::declaration)
                return true;
    }
    return false;
}

std::vector<std::string> Database::field_names(const Record &record) const
{
    std::vector<std::string> names;
    std::set<std::string> seen;
    for (const Layer &layer : record.layers)
        for (const FieldStmt &f : layer.cls->fields)
            if (f.kind == FieldStmt::declaration && seen.insert(f.name).second)
                names.push_back(f.name);
    return names;
}

Value Database::field(const Record &record, const std::string &name) const
{
    auto cached = record.cache.find(name);
    if (cached != record.cache.end())
        return cached->second;
    if (!record.resolving.insert(name).second)
        throw Error("recursive field " + record.name + "." + name);
    Value v;
    try {
        v = resolve_field(record, name);
    } catch (...) {
        record.resolving.erase(name);
        throw;
    }
    record.resolving.erase(name);
    record.cache.emplace(name, v);
    return v;
}

Value Database::resolve_field(const Record &record,
                              const std::string &name) const
{
    struct Source {
        const Expr *expr;
        Scope *scope;
        const std::vector<Range> *ranges;
    };
    const Type *type = nullptr;
    Source whole{nullptr, nullptr, nullptr};
    std::vector<Source> pieces;
    auto note = [&](const FieldStmt &f, Scope *scope) {
        if (f.kind == FieldStmt::declaration) {
            if (!type)
                type = f.type;
            if (f.value) {
                whole = {f.value, scope, nullptr};
                pieces.clear();
            }
        } else if (f.kind == FieldStmt::let) {
            if (f.ranges.empty()) {
                whole = {f.value, scope, nullptr};
                pieces.clear();
            } else {
                pieces.push_back({f.value, scope, &f.ranges});
            }
        }
    };
    auto apply_lets = [&](const LetFrame *innermost) {
        std::vector<const LetFrame *> frames;
        for (const LetFrame *f = innermost; f; f = f->outer)
            frames.push_back(f);
        for (size_t i = frames.size(); i-- > 0;) {
            const LetFrame &f = *frames[i];
            if (f.binding.name != name)
                continue;
            if (f.binding.ranges.empty()) {
                whole = {f.binding.value, f.scope, nullptr};
                pieces.clear();
            } else {
                pieces.push_back({f.binding.value, f.scope, &f.binding.ranges});
            }
        }
    };
    /* parents, the lets around the def, the body, the lets around the defm */
    for (size_t at = 0; at < record.layers.size(); ++at) {
        const Layer &layer = record.layers[at];
        if (at == record.own)
            apply_lets(record.lets);
        auto it = layer.cls->index.find(name);
        if (it != layer.cls->index.end())
            for (unsigned i : it->second)
                note(layer.cls->fields[i], layer.scope);
        if (layer.cls->lets)
            apply_lets(layer.cls->lets);
    }
    apply_lets(record.site_lets);
    if (!type)
        throw Error("record " + record.name + " has no field " + name);
    Value result;
    if (whole.expr)
        result = eval(*whole.expr, whole.scope, &record);
    result = convert(std::move(result), *type);
    for (const Source &piece : pieces) {
        auto where = positions(*piece.ranges, piece.scope, &record);
        Value v = eval(*piece.expr, piece.scope, &record);
        Type target;
        target.kind = Type::bits;
        target.width = static_cast<unsigned>(where.size());
        std::string unset_name;
        if (v.kind == Value::unset)
            unset_name = v.text;
        v = convert(std::move(v), target);
        if (!unset_name.empty() && v.bit_values.size() == 1)
            v.bit_vars = {{unset_name, -1}};
        if (result.kind != Value::bits)
            throw Error("a bit range assigned to " + name + ", not bits");
        for (size_t k = 0; k < where.size(); ++k) {
            if (where[k] >= result.bit_values.size())
                throw Error("bit " + std::to_string(where[k]) +
                            " is out of range in " + name);
            result.bit_values[where[k]] = v.bit_values[k];
            if (!v.bit_vars.empty() || !result.bit_vars.empty()) {
                result.bit_vars.resize(result.bit_values.size());
                if (k < v.bit_vars.size())
                    result.bit_vars[where[k]] = v.bit_vars[k];
                else
                    result.bit_vars[where[k]] = {};
            }
        }
    }
    return result;
}

} // namespace tablegen
