/* response-file.cpp: @FILE (command/response-file.h). */
#include "command/response-file.h"

#include <optional>

#include "text.h"

namespace command
{

template <class T> using List = common::Owned<common::vector<T>>;

static bool is_blank(char c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

/* The next word of `text`, taken off it, as GNU's programs quote: '...', "..."
   and \ before any character, also inside quotes.  False: there is none */
static bool gnu_word_take(std::string_view &text, List<char> &word)
{
    while (!text.empty() && is_blank(text.front()))
        text.remove_prefix(1);
    if (text.empty())
        return false;
    word.clear();
    char quote = 0;
    while (!text.empty() && (quote || !is_blank(text.front()))) {
        const char c = text.front();
        text.remove_prefix(1);
        if (c == '\\' && !text.empty()) {
            word.push_back(text.front());
            text.remove_prefix(1);
        } else if (quote && c == quote) {
            quote = 0;
        } else if (!quote && (c == '\'' || c == '"')) {
            quote = c;
        } else {
            word.push_back(c);
        }
    }
    return true;
}

namespace
{
struct Expansion {
    vroom::Files &files;
    vroom::Storage &storage;
    vroom::Diagnostics &diagnostics;
    List<std::string_view> &words;
};
} // namespace

static vroom::Status word_expand(Expansion &to, std::string_view word,
                                 uint32_t depth)
{
    static constexpr uint32_t deepest = 64; /* a file that names itself */
    vroom::Status status = vroom::Status::Ok;
    if (!word.starts_with('@') || word.size() == 1) {
        to.words.push_back(word);
        return status;
    }
    if (depth == deepest) {
        vroom::Storage text;
        to.diagnostics.add(
            {.severity = vroom::Severity::Error,
             .id = "err_drv_expand_response_file",
             .message = text.text_join({"failed to expand response file: "
                                        "recursive expansion of: '",
                                        text_after(word, 1), "'"})});
        return vroom::Status::Failed;
    }
    const std::optional<std::string_view> content =
        to.files.read(text_after(word, 1), status, to.diagnostics);
    if (status != vroom::Status::Ok)
        return status;
    if (!content) {
        to.words.push_back(word);
        return status;
    }
    std::string_view rest = *content;
    List<char> next;
    while (status == vroom::Status::Ok && gnu_word_take(rest, next))
        status = word_expand(
            to, to.storage.text_copy({next.data(), next.size()}), depth + 1);
    return status;
}

vroom::Status response_files_expand(
    Dialect dialect, common::VspanRange<const std::string_view> given,
    vroom::Files &files, vroom::Storage &storage,
    vroom::Diagnostics &diagnostics, List<std::string_view> &words)
{
    Expansion to = {.files = files,
                    .storage = storage,
                    .diagnostics = diagnostics,
                    .words = words};
    vroom::Status status = vroom::Status::Ok;
    for (size_t i = 0; i < given.size() && status == vroom::Status::Ok; i++) {
        if (i == 0 || !given[i].starts_with('@'))
            words.push_back(given[i]);
        else if (dialect == Dialect::Msvc) /* (other rules for \ and quotes) */
            status = vroom::unimplemented(diagnostics,
                                          "reading cl's response files");
        else
            status = word_expand(to, given[i], 0);
    }
    return status;
}

} // namespace command
