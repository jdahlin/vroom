/* help-table.h: an option table as --help shows it. */
#ifndef VCC_COMMAND_HELP_TABLE_H
#define VCC_COMMAND_HELP_TABLE_H

#include "common/buffer.h"
#include "option-table.h"

namespace command
{

template <class State, size_t N>
void help_table_print(const OptionTable<State, N> &table, common::Buffer &text)
{
    constexpr size_t column = 30;
    for (const Option<State> &option : table.all()) {
        if (option.help.empty())
            continue;
        const size_t start = text.n;
        common::buffer_append(&text, "  ");
        common::buffer_append(&text, option.dashes == Dashes::One ? "" : "-");
        common::buffer_append(&text, table.prefix());
        common::buffer_append(&text, option.name);
        common::buffer_append(&text, form_separator(option.form));
        common::buffer_append(&text, option.value);
        while (text.n < start + column)
            common::buffer_append(&text, " ");
        common::buffer_append(&text, option.help);
        for (size_t i = 0; i < option.choices.count; i++) {
            common::buffer_append(&text, i ? ", " : ": ");
            common::buffer_append(&text, option.choices.names[i]);
        }
        common::buffer_append(&text, "\n");
    }
}

} // namespace command
#endif
