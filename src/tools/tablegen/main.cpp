/* tablegen-dump: read .td files and print every record as JSON (name,
 * superclasses, resolved fields), for comparison with llvm-tblgen
 * --dump-json (src/bindings/test).  Fields that fail to resolve are listed
 * under "!errors".
 *   tablegen-dump [-I DIR]... [-D NAME]... FILE [--only NAME[,NAME...]] */
#include "tablegen.h"

#include <cstdio>
#include <set>

using namespace tablegen;

namespace
{
void json_string(std::string &out, const std::string &s)
{
    out += '"';
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += static_cast<char>(c);
        } else if (c == '\n') {
            out += "\\n";
        } else if (c == '\t') {
            out += "\\t";
        } else if (c < 0x20) {
            char buffer[8];
            std::snprintf(buffer, sizeof buffer, "\\u%04x", c);
            out += buffer;
        } else {
            out += static_cast<char>(c);
        }
    }
    out += '"';
}

void json_value(std::string &out, const Value &v)
{
    switch (v.kind) {
    case Value::unset:
        out += "null";
        break;
    case Value::integer:
        out += std::to_string(v.number);
        break;
    case Value::string:
        json_string(out, v.text);
        break;
    case Value::bits:
        out += '[';
        for (size_t i = 0; i < v.bit_values.size(); ++i) {
            if (i)
                out += ',';
            if (i < v.bit_vars.size() && !v.bit_vars[i].name.empty()) {
                out += "{\"var\":";
                json_string(out, v.bit_vars[i].name);
                if (v.bit_vars[i].index >= 0)
                    out += ",\"index\":" + std::to_string(v.bit_vars[i].index);
                out += "}";
            } else if (v.bit_values[i] < 0)
                out += "null";
            else
                out += std::to_string(v.bit_values[i]);
        }
        out += ']';
        break;
    case Value::list:
        out += '[';
        for (size_t i = 0; i < v.elements.size(); ++i) {
            if (i)
                out += ',';
            json_value(out, v.elements[i]);
        }
        out += ']';
        break;
    case Value::dag:
        out += "{\"dag\":[";
        for (size_t i = 0; i < v.elements.size(); ++i) {
            if (i)
                out += ',';
            out += '[';
            json_value(out, v.elements[i]);
            out += ',';
            json_string(out, v.names[i]);
            out += ']';
        }
        out += "]}";
        break;
    case Value::reference:
        out += "{\"def\":";
        json_string(out, v.record->name);
        out += '}';
        break;
    }
}
} // namespace

int main(int argc, char **argv)
{
    Database db;
    std::string file;
    std::string only;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "-I" && i + 1 < argc)
            db.include_dirs.push_back(argv[++i]);
        else if (a == "-D" && i + 1 < argc)
            db.defines.insert(argv[++i]);
        else if (a == "--skip-missing-includes")
            db.skip_missing_includes = true;
        else if (a == "--only" && i + 1 < argc)
            only = argv[++i];
        else
            file = a;
    }
    if (file.empty()) {
        std::fprintf(stderr, "usage: tablegen-dump [-I DIR] [-D NAME] FILE "
                             "[--only NAME[,NAME...]]\n");
        return 2;
    }
    try {
        db.read(file);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    std::set<std::string> wanted; /* --only NAME[,NAME...] */
    for (size_t at = 0; at < only.size();) {
        size_t end = only.find(',', at);
        if (end == std::string::npos)
            end = only.size();
        wanted.insert(only.substr(at, end - at));
        at = end + 1;
    }
    std::string out = "{\n";
    bool first = true;
    size_t errors = 0, fields = 0;
    /* resolving a field can make anonymous records: index, not iterators */
    for (size_t index = 0; index < db.records().size(); ++index) {
        const Record *r = db.records()[index];
        if (!wanted.empty() && !wanted.contains(r->name))
            continue;
        if (!first)
            out += ",\n";
        first = false;
        json_string(out, r->name);
        out += ":{\"!superclasses\":[";
        for (size_t i = 0; i < r->classes.size(); ++i) {
            if (i)
                out += ',';
            json_string(out, r->classes[i]->name);
        }
        out += ']';
        std::string failures;
        for (const auto &name : db.field_names(*r)) {
            ++fields;
            try {
                Value v = db.field(*r, name);
                out += ',';
                json_string(out, name);
                out += ':';
                json_value(out, v);
            } catch (const std::exception &e) {
                ++errors;
                if (!failures.empty())
                    failures += ',';
                json_string(failures, name + ": " + e.what());
            }
        }
        if (!failures.empty())
            out += ",\"!errors\":[" + failures + "]";
        out += '}';
    }
    out += "\n}\n";
    std::fwrite(out.data(), 1, out.size(), stdout);
    std::fprintf(stderr, "%zu records, %zu fields, %zu failed\n",
                 db.records().size(), fields, errors);
    return 0;
}
