// The import-declarations a source has before anything else but directives
// (doc/PLAN-modules.md, MO6).  Compiles that have the same ones are a group:
// its server analyses the units they import once, and a process is forked per
// file from there (boundary-server.cpp), which reads the file from its first
// line.  Nothing else has to be the same: an imported unit means the same
// whatever the file has before the import ([module.import]/7).
#include "vbuild.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace vbuild
{

namespace
{

// `at` after white space and comments, or the text's end
size_t after_space(const std::string &text, size_t at)
{
    while (at < text.size()) {
        if (std::isspace(static_cast<unsigned char>(text[at]))) {
            at++;
        } else if (text.compare(at, 2, "//") == 0) {
            at = text.find('\n', at);
        } else if (text.compare(at, 2, "/*") == 0) {
            at = text.find("*/", at + 2);
            if (at != std::string::npos)
                at += 2;
        } else {
            break;
        }
    }
    return std::min(at, text.size());
}

// The name of a module, of a part of one or of a partition at `at`, or empty
std::string name_at(const std::string &text, size_t at)
{
    size_t end = at;
    while (end < text.size() &&
           (std::isalnum(static_cast<unsigned char>(text[end])) ||
            text[end] == '_' || text[end] == '.' || text[end] == ':'))
        end++;
    return text.substr(at, end - at);
}

// Reads `keyword NAME;` that is a line of its own at *at, and goes past it:
// the line in one form, or empty
std::string declaration_at(const std::string &text, size_t *at,
                           const std::string &keyword)
{
    size_t next = *at + keyword.size();
    if (name_at(text, *at) != keyword)
        return "";
    while (next < text.size() && text[next] == ' ')
        next++;
    const std::string name = name_at(text, next);
    next += name.size();
    if (name.empty() || next >= text.size() || text[next] != ';')
        return "";
    // (the line's end, which the directive needs)
    size_t end = text.find('\n', next);
    if (end == std::string::npos ||
        text.find_first_not_of(" \t\r", next + 1) != end)
        return "";
    *at = after_space(text, end);
    return keyword + " " + name + ";\n";
}

// Past the preprocessing directives at `at`, or npos when a declaration
// after them may be in an #if, or a directive's end is not plain to see
size_t after_directives(const std::string &text, size_t at)
{
    int depth = 0;
    while (at < text.size() && text[at] == '#') {
        size_t end = text.find('\n', at);
        if (end == std::string::npos)
            return end;
        const std::string line = text.substr(at, end - at);
        if (line.find('\\') != std::string::npos ||
            line.find("/*") != std::string::npos)
            return std::string::npos;
        size_t word = line.find_first_not_of(" \t", 1);
        if (word != std::string::npos) {
            if (line.compare(word, 2, "if") == 0)
                depth++;
            else if (line.compare(word, 5, "endif") == 0)
                depth--;
        }
        at = after_space(text, end);
    }
    if (depth != 0)
        return std::string::npos;
    return at;
}

} // namespace

std::vector<std::string> leading_imports(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    std::stringstream read;
    read << file.rdbuf();
    const std::string text = read.str();
    std::vector<std::string> lines;
    size_t at = after_space(text, 0);
    // (`module;`, which a global module fragment begins with)
    if (name_at(text, at) == "module" && at + 6 < text.size() &&
        text[at + 6] == ';')
        at = after_space(text, at + 7);
    at = after_directives(text, at);
    if (at == std::string::npos)
        return lines;
    if (std::string module = declaration_at(text, &at, "module");
        !module.empty())
        lines.push_back(module);
    // (a continued line or anything unusual ends them: the file then shares
    // the imports before it, or none)
    for (;;) {
        std::string import = declaration_at(text, &at, "import");
        if (import.empty())
            return lines;
        lines.push_back(import);
    }
}

} // namespace vbuild
