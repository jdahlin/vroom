// vbuild: reading build.ninja (the format of ninja's manual, "Ninja file
// reference"): variables, rule, build, pool, default, include, subninja,
// $-escapes and line continuations.
#include "vbuild.h"

#include <cstring>
#include <fstream>
#include <sstream>

namespace vbuild
{

void EvalString::add_text(const std::string &s)
{
    if (s.empty())
        return;
    if (!pieces.empty() && !pieces.back().is_variable) {
        pieces.back().text += s;
        return;
    }
    pieces.push_back({s, false});
}

void EvalString::add_variable(const std::string &name)
{
    pieces.push_back({name, true});
}

std::string EvalString::unparsed() const
{
    std::string out;
    for (const Piece &p : pieces) {
        if (p.is_variable)
            out += "${" + p.text + "}";
        else
            out += p.text;
    }
    return out;
}

std::string Scope::lookup(const std::string &name) const
{
    for (const Scope *s = this; s; s = s->parent) {
        auto it = s->vars.find(name);
        if (it != s->vars.end())
            return it->second;
    }
    return std::string();
}

Rule *Scope::lookup_rule(const std::string &name)
{
    for (Scope *s = this; s; s = s->parent) {
        auto it = s->rules.find(name);
        if (it != s->rules.end())
            return it->second.get();
    }
    return nullptr;
}

static std::string evaluate(const EvalString &e, const Scope &scope)
{
    std::string out;
    for (const EvalString::Piece &p : e.pieces) {
        if (p.is_variable)
            out += scope.lookup(p.text);
        else
            out += p.text;
    }
    return out;
}

std::string canonicalize_path(const std::string &path)
{
    if (path.empty())
        return path;
    bool absolute = path[0] == '/';
    std::vector<std::string> parts;
    size_t i = 0;
    while (i <= path.size()) {
        size_t j = path.find('/', i);
        if (j == std::string::npos)
            j = path.size();
        std::string part = path.substr(i, j - i);
        i = j + 1;
        if (part.empty() || part == ".")
            continue;
        if (part == ".." && !parts.empty() && parts.back() != "..") {
            parts.pop_back();
            continue;
        }
        parts.push_back(part);
    }
    std::string out;
    if (absolute)
        out = "/";
    for (size_t k = 0; k < parts.size(); k++) {
        if (k)
            out += '/';
        out += parts[k];
    }
    if (out.empty())
        out = ".";
    return out;
}

namespace
{

bool is_varname_char(char c, bool braced)
{
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '_' || c == '-')
        return true;
    return braced && c == '.';
}

struct Parser {
    State &state;
    Scope *scope;
    std::string file;
    std::string text;
    size_t pos = 0;
    int line = 1;
    std::string *err;

    Parser(State &st, Scope *sc, std::string f, std::string t, std::string *e)
        : state(st), scope(sc), file(std::move(f)), text(std::move(t)), err(e)
    {
    }

    bool fail(const std::string &msg)
    {
        *err = file + ":" + std::to_string(line) + ": " + msg;
        return false;
    }

    bool at_end() const
    {
        return pos >= text.size();
    }
    char peek() const
    {
        if (at_end())
            return '\0';
        return text[pos];
    }

    // spaces, and $-newline continuations with the next line's indentation
    void skip_spaces()
    {
        for (;;) {
            if (peek() == ' ') {
                pos++;
                continue;
            }
            if (peek() == '$' && pos + 1 < text.size() &&
                text[pos + 1] == '\n') {
                pos += 2;
                line++;
                continue;
            }
            if (peek() == '$' && pos + 2 < text.size() &&
                text[pos + 1] == '\r' && text[pos + 2] == '\n') {
                pos += 3;
                line++;
                continue;
            }
            return;
        }
    }

    std::string read_ident()
    {
        size_t start = pos;
        while (!at_end() && is_varname_char(peek(), true))
            pos++;
        return text.substr(start, pos - start);
    }

    bool expect_newline()
    {
        skip_spaces();
        if (peek() == '#') {
            while (!at_end() && peek() != '\n')
                pos++;
        }
        if (peek() == '\r')
            pos++;
        if (at_end())
            return true;
        if (peek() != '\n')
            return fail(std::string("expected newline, got '") + peek() + "'");
        pos++;
        line++;
        return true;
    }

    // A value (path = false: to the end of the line) or a path (to an
    // unescaped space, ':', '|' or newline).
    bool read_eval(EvalString *out, bool path)
    {
        std::string lit;
        for (;;) {
            if (at_end())
                break;
            char c = peek();
            if (c == '\n' || c == '\r')
                break;
            if (path && (c == ' ' || c == ':' || c == '|'))
                break;
            if (c != '$') {
                lit += c;
                pos++;
                continue;
            }
            pos++;
            char d = peek();
            if (d == '$' || d == ' ' || d == ':') {
                lit += d;
                pos++;
                continue;
            }
            if (d == '\n' || d == '\r') {
                if (d == '\r')
                    pos++;
                pos++;
                line++;
                while (peek() == ' ')
                    pos++;
                continue;
            }
            if (d == '{') {
                pos++;
                size_t start = pos;
                while (!at_end() && is_varname_char(peek(), true))
                    pos++;
                if (peek() != '}')
                    return fail(
                        "bad $-escape (literal $ must be written as $$)");
                out->add_text(lit);
                lit.clear();
                out->add_variable(text.substr(start, pos - start));
                pos++;
                continue;
            }
            if (is_varname_char(d, false)) {
                size_t start = pos;
                while (!at_end() && is_varname_char(peek(), false))
                    pos++;
                out->add_text(lit);
                lit.clear();
                out->add_variable(text.substr(start, pos - start));
                continue;
            }
            return fail("bad $-escape (literal $ must be written as $$)");
        }
        out->add_text(lit);
        return true;
    }

    // "name = value" (the name already read)
    bool read_binding_value(EvalString *value)
    {
        skip_spaces();
        if (peek() != '=')
            return fail("expected '='");
        pos++;
        skip_spaces();
        if (!read_eval(value, false))
            return false;
        return expect_newline();
    }

    // Indented "name = value" lines after rule, build or pool.
    bool read_bindings(std::vector<std::pair<std::string, EvalString>> *out)
    {
        for (;;) {
            size_t save = pos;
            int save_line = line;
            size_t indent = 0;
            while (peek() == ' ') {
                pos++;
                indent++;
            }
            if (indent == 0 || peek() == '\n' || peek() == '\r' || at_end()) {
                pos = save;
                line = save_line;
                return true;
            }
            if (peek() == '#') {
                while (!at_end() && peek() != '\n')
                    pos++;
                if (!at_end()) {
                    pos++;
                    line++;
                }
                continue;
            }
            std::string name = read_ident();
            if (name.empty())
                return fail("expected variable name");
            EvalString value;
            if (!read_binding_value(&value))
                return false;
            out->push_back({name, value});
        }
    }

    bool read_paths(std::vector<EvalString> *out)
    {
        for (;;) {
            skip_spaces();
            EvalString e;
            if (!read_eval(&e, true))
                return false;
            if (e.pieces.empty())
                return true;
            out->push_back(e);
        }
    }

    bool parse_rule()
    {
        skip_spaces();
        std::string name = read_ident();
        if (name.empty())
            return fail("expected rule name");
        if (!expect_newline())
            return false;
        if (scope->rules.count(name))
            return fail("duplicate rule '" + name + "'");
        auto rule = std::make_unique<Rule>();
        rule->name = name;
        std::vector<std::pair<std::string, EvalString>> b;
        if (!read_bindings(&b))
            return false;
        for (auto &kv : b)
            rule->bindings[kv.first] = kv.second;
        if (!rule->bindings.count("command"))
            return fail("expected 'command =' line");
        scope->rules[name] = std::move(rule);
        return true;
    }

    bool parse_pool()
    {
        skip_spaces();
        std::string name = read_ident();
        if (name.empty())
            return fail("expected pool name");
        if (!expect_newline())
            return false;
        std::vector<std::pair<std::string, EvalString>> b;
        if (!read_bindings(&b))
            return false;
        auto pool = std::make_unique<Pool>();
        pool->name = name;
        for (auto &kv : b) {
            if (kv.first != "depth")
                return fail("unexpected variable '" + kv.first + "'");
            pool->depth = std::atoi(evaluate(kv.second, *scope).c_str());
        }
        if (state.pools.count(name))
            return fail("duplicate pool '" + name + "'");
        state.pools[name] = std::move(pool);
        return true;
    }

    bool parse_default()
    {
        std::vector<EvalString> paths;
        if (!read_paths(&paths))
            return false;
        if (paths.empty())
            return fail("expected target name");
        for (const EvalString &p : paths) {
            std::string path = canonicalize_path(evaluate(p, *scope));
            Node *n = state.find(path);
            if (!n)
                return fail("unknown target '" + path + "'");
            state.defaults.push_back(n);
        }
        return expect_newline();
    }

    bool parse_build()
    {
        std::vector<EvalString> outs, implicit_outs, ins, implicit_ins,
            order_ins, validations;
        if (!read_paths(&outs))
            return false;
        if (peek() == '|') {
            pos++;
            if (!read_paths(&implicit_outs))
                return false;
        }
        if (outs.empty() && implicit_outs.empty())
            return fail("expected path");
        if (peek() != ':')
            return fail("expected ':'");
        pos++;
        skip_spaces();
        std::string rule_name = read_ident();
        if (rule_name.empty())
            return fail("expected build command name");
        Rule *rule = nullptr;
        if (rule_name == "phony")
            rule = &state.phony;
        else
            rule = scope->lookup_rule(rule_name);
        if (!rule)
            return fail("unknown build rule '" + rule_name + "'");
        if (!read_paths(&ins))
            return false;
        while (peek() == '|') {
            if (pos + 1 < text.size() && text[pos + 1] == '|') {
                pos += 2;
                if (!read_paths(&order_ins))
                    return false;
            } else if (pos + 1 < text.size() && text[pos + 1] == '@') {
                pos += 2;
                if (!read_paths(&validations))
                    return false;
            } else {
                pos++;
                if (!read_paths(&implicit_ins))
                    return false;
            }
        }
        if (!expect_newline())
            return false;
        std::vector<std::pair<std::string, EvalString>> b;
        if (!read_bindings(&b))
            return false;

        auto edge = std::make_unique<Edge>();
        edge->rule = rule;
        edge->env = scope;
        // The edge's bindings are evaluated in the enclosing scope; its
        // paths see the bindings.
        auto edge_scope = std::make_unique<Scope>();
        edge_scope->parent = scope;
        for (auto &kv : b) {
            std::string v = evaluate(kv.second, *scope);
            edge->bindings[kv.first] = v;
            edge_scope->vars[kv.first] = v;
        }
        auto add_nodes = [&](std::vector<EvalString> &paths,
                             std::vector<Node *> *to) {
            for (EvalString &p : paths)
                to->push_back(
                    state.node(canonicalize_path(evaluate(p, *edge_scope))));
        };
        add_nodes(outs, &edge->outputs);
        edge->explicit_outs = edge->outputs.size();
        add_nodes(implicit_outs, &edge->outputs);
        add_nodes(ins, &edge->inputs);
        edge->explicit_ins = ins.size();
        add_nodes(implicit_ins, &edge->inputs);
        edge->implicit_ins = implicit_ins.size();
        add_nodes(order_ins, &edge->inputs);
        edge->order_only_ins = order_ins.size();
        add_nodes(validations, &edge->validations);

        std::string pool_name = edge->get("pool");
        if (!pool_name.empty()) {
            if (pool_name == "console") {
                edge->pool = &state.console;
            } else {
                auto it = state.pools.find(pool_name);
                if (it == state.pools.end())
                    return fail("unknown pool name '" + pool_name + "'");
                edge->pool = it->second.get();
            }
        }
        for (Node *o : edge->outputs) {
            if (o->in_edge)
                return fail("multiple rules generate " + o->path);
            o->in_edge = edge.get();
        }
        for (Node *i : edge->inputs)
            i->out_edges.push_back(edge.get());
        state.scopes.push_back(std::move(edge_scope));
        state.edges.push_back(std::move(edge));
        return true;
    }

    // build OUT | OUTS: dyndep | INS
    bool parse_dyndep_build(std::vector<DynamicDependency> *found)
    {
        std::vector<EvalString> outs, implicit_outs, ins;
        if (!read_paths(&outs))
            return false;
        if (outs.size() != 1)
            return fail("expected one explicit output");
        if (peek() == '|') {
            pos++;
            if (!read_paths(&implicit_outs))
                return false;
        }
        if (peek() != ':')
            return fail("expected ':'");
        pos++;
        skip_spaces();
        if (read_ident() != "dyndep")
            return fail("expected build command name 'dyndep'");
        skip_spaces();
        if (peek() == '|') {
            pos++;
            if (!read_paths(&ins))
                return false;
        }
        if (!expect_newline())
            return false;
        std::vector<std::pair<std::string, EvalString>> bindings;
        if (!read_bindings(&bindings))
            return false;
        std::string path = canonicalize_path(evaluate(outs[0], *scope));
        Node *out = state.find(path);
        if (!out || !out->in_edge)
            return fail("no build statement exists for '" + path + "'");
        DynamicDependency one;
        one.edge = out->in_edge;
        for (auto &kv : bindings) {
            if (kv.first != "restat")
                return fail("unexpected variable '" + kv.first + "'");
            one.edge->bindings["restat"] = evaluate(kv.second, *scope);
        }
        for (const EvalString &o : implicit_outs) {
            Node *made = state.node(canonicalize_path(evaluate(o, *scope)));
            if (made->in_edge == one.edge)
                continue;
            if (made->in_edge)
                return fail("multiple rules generate " + made->path);
            made->in_edge = one.edge;
            one.edge->outputs.push_back(made);
        }
        for (const EvalString &i : ins)
            one.inputs.push_back(
                state.node(canonicalize_path(evaluate(i, *scope))));
        found->push_back(std::move(one));
        return true;
    }

    bool parse_dyndep(std::vector<DynamicDependency> *found)
    {
        bool versioned = false;
        while (!at_end()) {
            if (peek() == '\n' || peek() == '\r') {
                line += peek() == '\n';
                pos++;
                continue;
            }
            if (peek() == '#') {
                while (!at_end() && peek() != '\n')
                    pos++;
                continue;
            }
            std::string word = read_ident();
            if (word == "ninja_dyndep_version") {
                EvalString value;
                if (!read_binding_value(&value))
                    return false;
                std::string version = evaluate(value, *scope);
                if (version != "1" && version != "1.0")
                    return fail(
                        "unsupported 'ninja_dyndep_version = " + version + "'");
                versioned = true;
                continue;
            }
            if (!versioned)
                return fail("expected 'ninja_dyndep_version = ...'");
            if (word != "build")
                return fail("unexpected '" + word + "'");
            if (!parse_dyndep_build(found))
                return false;
        }
        if (!versioned)
            return fail("expected 'ninja_dyndep_version = ...'");
        return true;
    }

    bool parse_include(bool new_scope)
    {
        skip_spaces();
        EvalString e;
        if (!read_eval(&e, true))
            return false;
        std::string path = evaluate(e, *scope);
        if (!expect_newline())
            return false;
        std::ifstream f(path, std::ios::binary);
        if (!f)
            return fail("loading '" + path + "': " + std::strerror(errno));
        std::stringstream ss;
        ss << f.rdbuf();
        Scope *sc = scope;
        if (new_scope) {
            auto child = std::make_unique<Scope>();
            child->parent = scope;
            sc = child.get();
            state.scopes.push_back(std::move(child));
        }
        Parser sub(state, sc, path, ss.str(), err);
        return sub.parse();
    }

    bool parse()
    {
        while (!at_end()) {
            char c = peek();
            if (c == '\n') {
                pos++;
                line++;
                continue;
            }
            if (c == '\r' || c == ' ') {
                // a line of spaces, or a comment after them
                size_t save = pos;
                while (peek() == ' ' || peek() == '\r')
                    pos++;
                if (peek() == '\n' || peek() == '#' || at_end()) {
                    if (peek() == '#') {
                        while (!at_end() && peek() != '\n')
                            pos++;
                    }
                    continue;
                }
                pos = save;
                return fail("unexpected indent");
            }
            if (c == '#') {
                while (!at_end() && peek() != '\n')
                    pos++;
                continue;
            }
            std::string word = read_ident();
            if (word.empty())
                return fail(std::string("unexpected '") + c + "'");
            bool ok = false;
            if (word == "rule") {
                ok = parse_rule();
            } else if (word == "build") {
                ok = parse_build();
            } else if (word == "default") {
                ok = parse_default();
            } else if (word == "pool") {
                ok = parse_pool();
            } else if (word == "include") {
                ok = parse_include(false);
            } else if (word == "subninja") {
                ok = parse_include(true);
            } else {
                EvalString value;
                ok = read_binding_value(&value);
                if (ok)
                    scope->vars[word] = evaluate(value, *scope);
            }
            if (!ok)
                return false;
        }
        return true;
    }
};

} // namespace

bool load_manifest(State &state, const std::string &file, std::string *err)
{
    std::ifstream f(file, std::ios::binary);
    if (!f) {
        *err = "loading '" + file + "': " + std::strerror(errno);
        return false;
    }
    std::stringstream ss;
    ss << f.rdbuf();
    Parser p(state, &state.root, file, ss.str(), err);
    return p.parse();
}

bool load_dyndep(State &state, const std::string &file,
                 std::vector<DynamicDependency> *found, std::string *err)
{
    std::ifstream f(file, std::ios::binary);
    if (!f) {
        *err = "loading '" + file + "': " + std::strerror(errno);
        return false;
    }
    std::stringstream ss;
    ss << f.rdbuf();
    Scope own;
    Parser p(state, &own, file, ss.str(), err);
    return p.parse_dyndep(found);
}

State::State()
{
    phony.name = "phony";
    console.name = "console";
    console.depth = 1;
}

Node *State::node(const std::string &path)
{
    auto it = nodes.find(path);
    if (it != nodes.end())
        return it->second.get();
    auto n = std::make_unique<Node>();
    n->path = path;
    Node *raw = n.get();
    nodes[path] = std::move(n);
    return raw;
}

Node *State::find(const std::string &path) const
{
    auto it = nodes.find(path);
    if (it == nodes.end())
        return nullptr;
    return it->second.get();
}

std::vector<Node *> State::roots() const
{
    std::vector<Node *> out;
    for (const auto &e : edges) {
        for (Node *o : e->outputs) {
            if (o->out_edges.empty())
                out.push_back(o);
        }
    }
    return out;
}

bool Edge::is_phony() const
{
    return rule->name == "phony" && rule->bindings.empty();
}

static std::string shell_escape(const std::string &s)
{
    bool plain = true;
    for (char c : s) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || std::strchr("_+-./=,:@%", c);
        if (!ok) {
            plain = false;
            break;
        }
    }
    if (plain && !s.empty())
        return s;
    std::string out = "'";
    for (char c : s) {
        if (c == '\'')
            out += "'\\''";
        else
            out += c;
    }
    out += "'";
    return out;
}

static std::string join_paths(const std::vector<Node *> &nodes, size_t begin,
                              size_t end, char sep)
{
    std::string out;
    for (size_t i = begin; i < end; i++) {
        if (i > begin)
            out += sep;
        out += shell_escape(nodes[i]->path);
    }
    return out;
}

std::string Edge::get(const std::string &var) const
{
    if (var == "in")
        return join_paths(inputs, 0, explicit_ins, ' ');
    if (var == "in_newline")
        return join_paths(inputs, 0, explicit_ins, '\n');
    if (var == "out")
        return join_paths(outputs, 0, explicit_outs, ' ');
    auto b = bindings.find(var);
    if (b != bindings.end())
        return b->second;
    auto r = rule->bindings.find(var);
    if (r != rule->bindings.end()) {
        std::string out;
        for (const EvalString::Piece &p : r->second.pieces) {
            if (!p.is_variable) {
                out += p.text;
                continue;
            }
            // a rule variable may name another rule variable, or $in/$out
            if (p.text == var)
                out += env->lookup(p.text);
            else
                out += get(p.text);
        }
        return out;
    }
    return env->lookup(var);
}

} // namespace vbuild
