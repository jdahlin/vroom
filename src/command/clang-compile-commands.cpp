/*
 * clang-compile-commands.cpp: -MJ, a command's compiles as entries of a
 * compile_commands.json (command/clang.h).
 */
#include <array>

#include "command/clang.h"
#include "common/json.h"
#include "text.h"

namespace command::clang
{

/* a word that is not of the compile, or that the entry has elsewhere, and how
   many words it takes (0: it stays) */
static uint32_t word_skipped(std::string_view word)
{
    static constexpr auto with_value = std::to_array<std::string_view>(
        {"-o", "-MJ", "-MF", "-MT", "-MQ", "-x", "-Xlinker"});
    for (const std::string_view option : with_value) {
        if (word == option)
            return 2;
        if (word.starts_with(option) && option != "-Xlinker")
            return 1;
    }
    const bool is_other = word.starts_with("-M") || word.starts_with("-Wl,") ||
                          word.starts_with("-l") || word.starts_with("-L") ||
                          word.starts_with("--target=");
    return is_other ? 1 : 0;
}

static std::string_view language_word(const vroom::LanguageOptions &language)
{
    if (std::holds_alternative<vroom::CxxOptions>(language))
        return "-xc++";
    if (std::holds_alternative<vroom::RustOptions>(language))
        return "-xrust";
    if (std::holds_alternative<vroom::AssemblerOptions>(language))
        return "-xassembler-with-cpp";
    return "-xc";
}

void compile_commands_print(const vroom::Plan &plan,
                            common::VspanRange<const std::string_view> words,
                            std::string_view triple, common::Buffer &text)
{
    vroom::Storage storage;
    for (const vroom::CompileJob &job : plan.compiles) {
        const std::string_view output = job.source.outputs.main;
        common::buffer_append(&text, "{ \"directory\": ");
        common::json_string_append(text, job.place.directory);
        common::buffer_append(&text, ", \"file\": ");
        common::json_string_append(text, job.source.path);
        if (!output.empty()) {
            common::buffer_append(&text, ", \"output\": ");
            common::json_string_append(text, output);
        }
        common::buffer_append(&text, ", \"arguments\": [");
        common::json_string_append(text, words.empty() ? "vcc" : words[0]);
        for (const std::string_view word :
             {language_word(job.source.language), job.source.path}) {
            common::buffer_append(&text, ", ");
            common::json_string_append(text, word);
        }
        if (!output.empty()) {
            common::buffer_append(&text, ", \"-o\", ");
            common::json_string_append(text, output);
        }
        for (uint32_t i = 1; i < words.size(); i++) {
            const std::string_view word = words[i];
            const uint32_t skipped = word_skipped(word);
            bool is_input = false;
            for (const vroom::CompileJob &one : plan.compiles)
                is_input = is_input || word == one.source.path;
            if (skipped || is_input) {
                i += skipped ? skipped - 1 : 0;
                continue;
            }
            common::buffer_append(&text, ", ");
            common::json_string_append(text, word);
        }
        common::buffer_append(&text, ", ");
        common::json_string_append(text,
                                   storage.text_join({"--target=", triple}));
        common::buffer_append(&text, "]},\n");
    }
}

} // namespace command::clang
