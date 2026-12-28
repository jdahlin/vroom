/* depfile.cpp: make's rule for what a compile read (depfile.h). */
#include "depfile.h"

#include <stdint.h>

namespace vroom
{

static void add(common::Buffer &text, std::string_view part)
{
    common::buffer_append(&text, part.data(), part.size());
}

/* clang leaves "./" out */
static std::string_view shown(const char *file)
{
    std::string_view name = file;
    while (name.starts_with("./"))
        name.remove_prefix(2);
    return name;
}

void depfile_append(const DependencyRule &rule, common::Buffer &text)
{
    static constexpr size_t line_length = 75;
    size_t column = 0;
    for (const std::string_view target : rule.targets) {
        if (column) {
            add(text, " ");
            column++;
        }
        add(text, target);
        column += target.size();
    }
    add(text, ":");
    column++;
    for (uint32_t i = 0; i < rule.files.size(); i++) {
        const std::string_view name = shown(rule.files[i]);
        if (i == 0 && name == "<stdin>")
            continue;
        /* (room for " \" after it) */
        if (column + name.size() + 3 > line_length) {
            add(text, " \\\n ");
            column = 2;
        }
        add(text, " ");
        add(text, name);
        column += name.size() + 1;
    }
    add(text, "\n");
    if (!rule.phony_targets)
        return;
    for (uint32_t i = 1; i < rule.files.size(); i++) {
        add(text, shown(rule.files[i]));
        add(text, ":\n");
    }
}

} // namespace vroom
