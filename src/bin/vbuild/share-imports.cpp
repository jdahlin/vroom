// The import-declarations a source begins with (doc/PLAN-modules.md, MO6).
// Compiles that begin with the same ones are a group: its server analyses
// them once, and a process is forked per file from there
// (boundary-server.cpp).  Nothing else has to be the same: only what no
// file can have changed before them is shared.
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

// The name of a module or part of one at `at`, or empty
std::string name_at(const std::string &text, size_t at)
{
    size_t end = at;
    while (end < text.size() &&
           (std::isalnum(static_cast<unsigned char>(text[end])) ||
            text[end] == '_' || text[end] == '.'))
        end++;
    return text.substr(at, end - at);
}

} // namespace

std::string leading_imports(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    std::stringstream read;
    read << file.rdbuf();
    const std::string text = read.str();
    std::string lines;
    // (a continued line or anything unusual ends them: the file then shares
    // the imports before it, or none)
    for (size_t at = after_space(text, 0); name_at(text, at) == "import";) {
        at += 6;
        while (at < text.size() && text[at] == ' ')
            at++;
        const std::string name = name_at(text, at);
        at += name.size();
        if (name.empty() || at >= text.size() || text[at] != ';')
            break;
        // (the line's end, which the directive needs)
        size_t end = text.find('\n', at);
        if (end == std::string::npos ||
            text.find_first_not_of(" \t\r", at + 1) != end)
            break;
        lines += "import " + name + ";\n";
        at = after_space(text, end);
    }
    return lines;
}

} // namespace vbuild
