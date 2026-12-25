/* scan.cpp: vbuild's reader of a build.ninja file (rules, edges, variables). */
#include "common/hash.h"
#include "port/fd.h"
#include "scan.h"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace vbuild
{

std::string absolute_path(const std::string &path)
{
    char *p = port::path_real(path.c_str(), nullptr);
    if (!p)
        return std::string();
    std::string out = p;
    std::free(p);
    return out;
}

namespace
{

bool word_start(char c)
{
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}

bool word_part(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

// comments become a space and line splices go; string contents stay (a word
// too many only makes the answers more careful)
std::string stripped(const std::string &s)
{
    std::string out;
    out.reserve(s.size());
    char quote = 0;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i], d = i + 1 < s.size() ? s[i + 1] : 0;
        if (c == '\\' && d == '\n') {
            i++;
            continue;
        }
        if (quote) {
            out += c;
            if (c == '\\' && d) {
                out += d;
                i++;
            } else if (c == quote || c == '\n') {
                quote = 0;
            }
            continue;
        }
        if (c == '/' && d == '/') {
            while (i + 1 < s.size() && s[i + 1] != '\n')
                i++;
            continue;
        }
        if (c == '/' && d == '*') {
            size_t end = s.find("*/", i + 2);
            i = end == std::string::npos ? s.size() : end + 1;
            out += ' ';
            continue;
        }
        // (a digit separator is no character literal)
        if (c == '"' || (c == '\'' && (out.empty() || !word_part(out.back()))))
            quote = c;
        out += c;
    }
    return out;
}

std::string word_at(const std::string &s, size_t *at)
{
    while (*at < s.size() && (s[*at] == ' ' || s[*at] == '\t'))
        (*at)++;
    size_t from = *at;
    while (*at < s.size() && word_part(s[*at]))
        (*at)++;
    return s.substr(from, *at - from);
}

uint64_t mix(uint64_t hash, const std::string &s)
{
    return common::hash_fnv1a_byte(common::hash_fnv1a(s.data(), s.size(), hash),
                                   '\n');
}

} // namespace

Scanner::Scanner(const std::vector<std::string> &argv)
{
    std::vector<std::string> system;
    for (size_t i = 0; i < argv.size(); i++) {
        const std::string &a = argv[i];
        auto value = [&](const char *flag, std::vector<std::string> *to) {
            std::string f = flag;
            if (a == f && i + 1 < argv.size())
                to->push_back(argv[++i]);
            else if (a.size() > f.size() && a.rfind(f, 0) == 0)
                to->push_back(a.substr(f.size()));
            else
                return false;
            return true;
        };
        if (a.rfind("-D", 0) == 0 && a.size() > 2) {
            size_t eq = a.find('=');
            if (eq != std::string::npos)
                define(a.substr(2, eq - 2), a.substr(eq + 1));
        }
        if (!value("-iquote", &quoted_) && !value("-isystem", &system))
            value("-I", &angled_);
    }
    angled_.insert(angled_.end(), system.begin(), system.end());
}

void Scanner::define(const std::string &name, const std::string &value)
{
    size_t from = value.find_first_not_of(" \t");
    size_t to = value.find_last_not_of(" \t\r");
    std::string v;
    if (from != std::string::npos)
        v = value.substr(from, to - from + 1);
    if (v.size() > 2 && (v.front() == '"' || v.front() == '<'))
        defines_[name].first.insert(v);
    else
        defines_[name].second = true;
}

const Scanner::File &Scanner::read(const std::string &path)
{
    auto it = files_.find(path);
    if (it != files_.end())
        return it->second;
    File &f = files_[path];
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    std::string text = stripped(ss.str());
    for (size_t i = 0; i < text.size();) {
        if (!word_start(text[i])) {
            i++;
            continue;
        }
        size_t from = i;
        while (i < text.size() && word_part(text[i]))
            i++;
        f.words.insert(text.substr(from, i - from));
    }
    f.text = mix(0, text);
    std::istringstream lines(text);
    std::string line, tested;
    int directives = 0, depth = 0;
    // the identifiers of a stretch of a line, strings passed over
    auto identifiers_of = [](const std::string &s, size_t from,
                             std::unordered_set<std::string> *all,
                             std::unordered_set<std::string> *called) {
        for (size_t i = from; i < s.size();) {
            if (s[i] == '"' || (s[i] == '\'' && (!i || !word_part(s[i - 1])))) {
                size_t j = i + 1;
                while (j < s.size() && s[j] != s[i])
                    j += 1 + (s[j] == '\\');
                i = j + 1;
                continue;
            }
            if (!word_part(s[i])) {
                i++;
                continue;
            }
            size_t start = i;
            while (i < s.size() && word_part(s[i]))
                i++;
            std::string word = s.substr(start, i - start);
            size_t next = s.find_first_not_of(" \t\r", i);
            // (a '(' on a later line counts too)
            if (called && (next == std::string::npos || s[next] == '('))
                called->insert(word);
            all->insert(std::move(word));
        }
    };
    while (std::getline(lines, line)) {
        size_t at = line.find_first_not_of(" \t");
        if (at == std::string::npos || line[at] != '#') {
            identifiers_of(line, 0, &f.code, &f.calls);
            continue;
        }
        at++;
        std::string d = word_at(line, &at);
        directives++;
        if (d == "include" || d == "include_next" || d == "import" ||
            d == "define" || d == "undef")
            f.directives = mix(f.directives, line);
        if (d == "if" || d == "ifdef" || d == "ifndef" || d == "elif" ||
            d == "elifdef" || d == "elifndef")
            identifiers_of(line, at, &f.tested, nullptr);
        if (d == "if" || d == "ifdef" || d == "ifndef")
            depth++;
        else if (d == "endif")
            depth--;
        if (d == "pragma") {
            // (one a condition may skip is no guard; the include guard's is)
            size_t word = at;
            f.once =
                f.once || (word_at(line, &word) == "once" &&
                           (depth == 0 || (depth == 1 && !f.guard.empty())));
        }
        if (d == "ifndef" && directives == 1) {
            tested = word_at(line, &at);
        } else if (d == "define" || d == "undef") {
            Line l{d == "define" ? Line::Define : Line::Undefine,
                   word_at(line, &at)};
            if (l.kind == Line::Undefine)
                for (Line &earlier : f.lines)
                    if (earlier.kind == Line::Define && earlier.name == l.name)
                        earlier.undone = true;
            if (l.kind == Line::Define) {
                l.function_like = at < line.size() && line[at] == '(';
                l.value = line.substr(at);
                define(l.name, l.value);
            }
            if (directives == 2 && l.name == tested)
                f.guard = tested;
            f.lines.push_back(l);
        } else if (d == "include" || d == "include_next" || d == "import") {
            Line l{Line::Include, ""};
            l.next = d == "include_next";
            while (at < line.size() && (line[at] == ' ' || line[at] == '\t'))
                at++;
            char open = at < line.size() ? line[at] : 0;
            size_t end = std::string::npos;
            if (open == '"')
                end = line.find('"', at + 1);
            else if (open == '<')
                end = line.find('>', at + 1);
            if (end == std::string::npos) {
                l.computed = true;
                l.name = word_at(line, &at);
            } else {
                l.angled = open == '<';
                l.name = line.substr(at + 1, end - at - 1);
            }
            f.lines.push_back(l);
        }
    }
    return f;
}

std::string Scanner::resolve(const Line &line, const std::string &from)
{
    std::string key = line.name;
    key += line.angled ? '>' : '"';
    key += line.next ? '+' : ' ';
    // (an angled include does not depend on who asks, but include_next does)
    if (line.next)
        key += from;
    else if (!line.angled)
        key.append(from, 0, from.rfind('/'));
    auto it = resolved_.find(key);
    if (it == resolved_.end())
        it = resolved_.emplace(key, resolve_on_disk(line, from)).first;
    return it->second;
}

std::string Scanner::resolve_on_disk(const Line &line,
                                     const std::string &from) const
{
    auto in = [&](const std::string &dir) {
        std::string path = dir + "/" + line.name;
        port::FileStat st;
        if (port::path_stat(path.c_str(), &st) == 0 &&
            port::mode_is_regular(st.st_mode))
            return absolute_path(path);
        return std::string();
    };
    if (!line.name.empty() && line.name[0] == '/')
        return absolute_path(line.name);
    if (!line.angled) {
        std::string r = in(from.substr(0, from.rfind('/')));
        for (size_t i = 0; r.empty() && i < quoted_.size(); i++)
            r = in(quoted_[i]);
        if (!r.empty() && !line.next)
            return r;
    }
    for (const std::string &dir : angled_) {
        std::string r = in(dir);
        // include_next: the first that is not the includer itself
        if (!r.empty() && !(line.next && r == from))
            return r;
    }
    return std::string(); // a system header: none of the project's
}

std::string Scanner::follow(const Line &line, const std::string &from)
{
    std::string to = resolve(line, from);
    if (to.empty() && !line.computed && !line.name.empty())
        system_names_.insert("<" + line.name + ">");
    return to;
}

void Scanner::read_system(const std::vector<std::string> &files,
                          const std::string &cache)
{
    std::unordered_set<std::string> *sets[] = {&system_.words, &system_.code,
                                               &system_.calls, &system_.tested};
    std::string list;
    for (const std::string &f : files)
        list += f + ' ';
    // the cache: the list, then each set on a line
    port::FileStat kept, now;
    std::ifstream in(cache);
    std::string line;
    bool fresh = port::path_stat(cache.c_str(), &kept) == 0 &&
                 std::getline(in, line) && line == list;
    for (size_t i = 0; fresh && i < files.size(); i++)
        fresh = port::path_stat(files[i].c_str(), &now) == 0 &&
                now.st_mtim.tv_sec <= kept.st_mtim.tv_sec;
    if (fresh) {
        for (auto *set : sets) {
            fresh = fresh && std::getline(in, line);
            std::istringstream words(line);
            for (std::string w; words >> w;)
                set->insert(w);
        }
        if (fresh)
            return;
    }
    for (const std::string &f : files) {
        const File &r = read(f);
        system_.words.insert(r.words.begin(), r.words.end());
        system_.code.insert(r.code.begin(), r.code.end());
        system_.calls.insert(r.calls.begin(), r.calls.end());
        system_.tested.insert(r.tested.begin(), r.tested.end());
    }
    std::ofstream out(cache, std::ios::trunc);
    out << list << '\n';
    for (auto *set : sets) {
        for (const std::string &w : *set)
            out << w << ' ';
        out << '\n';
    }
}

bool Scanner::system_tests_or_expands(const std::string &name,
                                      bool function_like)
{
    return system_.tested.count(name) ||
           (function_like ? system_.calls : system_.code).count(name);
}

bool Scanner::closure(const std::string &file, std::set<std::string> *reached)
{
    std::string start = absolute_path(file);
    if (start.empty())
        return false;
    bool followed = true;
    std::vector<std::string> work = {start};
    std::vector<std::pair<std::string, std::string>> macros; // includer, name
    reached->insert(start);
    auto reach = [&](const Line &l, const std::string &from) {
        std::string to = follow(l, from);
        if (!to.empty() && reached->insert(to).second)
            work.push_back(to);
    };
    for (;;) {
        while (!work.empty()) {
            std::string path = work.back();
            work.pop_back();
            for (const Line &l : read(path).lines) {
                if (l.kind != Line::Include)
                    continue;
                if (l.computed)
                    macros.emplace_back(path, l.name);
                else
                    reach(l, path);
            }
        }
        // once all is read, what the macros are defined as
        for (const auto &m : macros) {
            auto d = defines_.find(m.second);
            if (d == defines_.end())
                continue;
            if (d->second.second)
                followed = false;
            for (const std::string &v : d->second.first) {
                Line l{Line::Include, v.substr(1, v.size() - 2)};
                l.angled = v[0] == '<';
                reach(l, m.first);
            }
        }
        if (work.empty())
            return followed;
    }
}

std::vector<std::string> Scanner::in_order(const std::string &source)
{
    std::vector<std::string> order;
    std::string start = absolute_path(source);
    if (start.empty())
        return order;
    std::unordered_set<std::string> seen = {start};
    // depth first, in the text's order: what the preprocessor does
    std::vector<std::pair<std::string, size_t>> open = {{start, 0}};
    while (!open.empty()) {
        const std::string path = open.back().first;
        const File &f = read(path);
        size_t i = open.back().second++;
        if (i >= f.lines.size()) {
            open.pop_back();
            continue;
        }
        const Line &l = f.lines[i];
        if (l.kind != Line::Include || l.computed)
            continue;
        std::string to = resolve(l, path);
        if (to.empty() || !seen.insert(to).second)
            continue;
        order.push_back(to);
        open.emplace_back(to, 0);
    }
    return order;
}

std::unordered_set<std::string>
Scanner::identifiers(const std::set<std::string> &files)
{
    std::unordered_set<std::string> out;
    for (const std::string &f : files) {
        const File &r = read(f);
        out.insert(r.words.begin(), r.words.end());
    }
    return out;
}

bool Scanner::changes(const Defines &defines, const std::string &header)
{
    if (defines.empty())
        return false;
    auto it = closures_.find(header);
    if (it == closures_.end()) {
        std::set<std::string> files;
        closure(header, &files);
        std::vector<const File *> read_files;
        for (const std::string &f : files)
            read_files.push_back(&read(f));
        it = closures_.emplace(header, std::move(read_files)).first;
    }
    for (const auto &d : defines)
        for (const File *f : it->second)
            if (f->tested.count(d.first) ||
                (d.second ? f->calls : f->code).count(d.first))
                return true;
    return false;
}

bool Scanner::walk(const std::string &file, const std::set<std::string> &shared,
                   const std::unordered_set<std::string> &names,
                   std::set<std::string> *seen, bool *defined)
{
    const File &f = read(file);
    for (const Line &l : f.lines) {
        if (l.kind != Line::Include) {
            // (a name with a leading underscore configures the system's
            // headers, which are not read here)
            if (l.name == f.guard)
                continue;
            // the source's own: whatever names it; a header's: where a
            // later one tests or expands it
            if (file == source_) {
                if (names.count(l.name) || system_.words.count(l.name))
                    *defined = true;
            } else if (l.kind == Line::Define && !l.undone) {
                from_headers_.emplace(l.name, l.function_like);
            }
            continue;
        }
        if (l.computed) {
            if (*defined)
                return true;
            continue;
        }
        std::string to = resolve(l, file);
        // what the prefix holds, a system header among it, was read first
        if (*defined && (to.empty() || shared.count(to)))
            return true;
        // a system header, directly or through a shared one
        if (to.empty() || shared.count(to))
            for (const auto &d : from_headers_)
                if (system_tests_or_expands(d.first, d.second))
                    return true;
        if (shared.count(to) && changes(from_headers_, to))
            return true;
        if (!to.empty() && !shared.count(to) && seen->insert(to).second &&
            walk(to, shared, names, seen, defined))
            return true;
    }
    return false;
}

bool Scanner::redefines_before(const std::string &source,
                               const std::set<std::string> &shared,
                               const std::unordered_set<std::string> &names)
{
    std::set<std::string> seen;
    bool defined = false;
    std::string start = absolute_path(source);
    source_ = start;
    from_headers_.clear();
    return start.empty() || walk(start, shared, names, &seen, &defined);
}

uint64_t Scanner::fingerprint(const std::string &source)
{
    std::set<std::string> reached;
    if (!closure(source, &reached))
        return 0;
    uint64_t hash = mix(0, std::to_string(read(absolute_path(source)).text));
    for (const std::string &f : reached)
        hash = mix(mix(hash, f), std::to_string(read(f).directives));
    return hash | 1;
}

namespace
{
const char *const kVerified = ".vbuild-verified";
}

Verified::Verified()
{
    std::ifstream f(kVerified);
    std::string object;
    uint64_t fingerprint = 0;
    while (std::getline(f, object, '\t') && f >> fingerprint) {
        by_object_[object] = fingerprint;
        f.ignore();
    }
}

uint64_t Verified::get(const std::string &object) const
{
    std::lock_guard<std::mutex> lock(mu_);
    auto it = by_object_.find(object);
    if (it == by_object_.end())
        return 0;
    return it->second;
}

void Verified::set(const std::string &object, uint64_t fingerprint)
{
    std::lock_guard<std::mutex> lock(mu_);
    uint64_t &at = by_object_[object];
    if (at == fingerprint)
        return;
    at = fingerprint;
    changed_ = true;
}

void Verified::save() const
{
    if (!changed_)
        return;
    std::ofstream f(kVerified, std::ios::trunc);
    for (const auto &e : by_object_)
        f << e.first << '\t' << e.second << '\n';
}

} // namespace vbuild
