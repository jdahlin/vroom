/* make-quote.cpp: quoting a name for make (make-quote.h), as clang does. */
#include "command/make-quote.h"
#include "text.h"

namespace command
{

std::string_view make_quote(vroom::Storage &storage, std::string_view name)
{
    std::string_view quoted;
    while (true) {
        const size_t special = name.find_first_of("$# \t");
        const std::string_view plain = text_first(name, special);
        if (special == name.npos)
            return quoted.empty() ? plain : storage.text_join({quoted, plain});
        /* (a dollar is doubled, the others have a backslash) */
        const std::string_view mark = name[special] == '$' ? "$" : "\\";
        quoted = storage.text_join(
            {quoted, plain, mark, text_first(text_after(name, special), 1)});
        name = text_after(name, special + 1);
    }
}

} // namespace command
