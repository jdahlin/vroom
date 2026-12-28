/*
 * option-table.h: a command line's options as one table, for every front end.
 *
 * Purpose: an option is one row, and the row is all there is to it: how it is
 * written, what it does and what --help says.
 *
 *     Row::toggle("-fwrapv", signed_overflow, "Signed overflow wraps"),
 *
 * Made from the rows when vroom is compiled, so nothing is written twice and
 * nothing is built at start:
 *   every spelling, with the -fno- form of a Toggle; sorted; each with a link
 *   to the longest shorter spelling it begins with; an OptionId per row, by
 *   spelling: options.id("-MF") does not compile when there is no such option.
 * Two rows of one spelling, or a name too long, do not compile either.
 *
 * Boundary: this file knows forms (what is the option, what its value), no
 * option and no compiler.  `apply` writes to the front end's own State and
 * reads no other word: what depends on several options is decided after the
 * last word, in one place.
 */
#ifndef VCC_COMMAND_OPTION_TABLE_H
#define VCC_COMMAND_OPTION_TABLE_H

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

#include "text.h"

namespace command
{

/* ---- the names of an enumeration's values ---- */

/* A value as options spell it.  Several names may have one value; the first is
   the one that is printed */
template <class T> struct ValueName {
    std::string_view name;
    T value;

    constexpr ValueName(std::string_view spelled, T meant)
        : name(spelled), value(meant)
    {
    }
};

/* null: no value has this name */
template <class T, size_t N>
constexpr const T *value_find(const std::array<ValueName<T>, N> &names,
                              std::string_view name)
{
    for (const ValueName<T> &one : names)
        if (one.name == name)
            return &one.value;
    return nullptr;
}

/* the names alone, for a row's `choices` */
template <const auto &Names> consteval auto names_make()
{
    std::array<std::string_view, Names.size()> names;
    for (size_t i = 0; i < names.size(); i++)
        names[i] = Names[i].name;
    return names;
}
template <const auto &Names>
inline constexpr auto names_of = names_make<Names>();

struct Choices {
    const std::string_view *names = nullptr;
    size_t count = 0;
};

/* ---- rows ---- */

/* How an option is written, with -name as its name */
enum class Form : uint8_t {
    Flag,             /* -name */
    Toggle,           /* -fname and -fno-name, -name and -no-name */
    Joined,           /* -nameVALUE */
    JoinedOrEmpty,    /* -nameVALUE, -name */
    Separate,         /* -name VALUE */
    JoinedOrSeparate, /* -nameVALUE, -name VALUE */
    EqualsOrSeparate  /* -name=VALUE, -name VALUE */
};

/* An option as it stood on the command line */
struct Argument {
    std::string_view word; /* all of it, for messages */
    std::string_view value;
    bool on = true; /* false: the -no- form of a Toggle */
};

template <class State> struct Option {
    std::string_view name;
    Form form = Form::Flag;
    /* null: accepted, and rightly without effect here (-pipe) */
    void (*apply)(State &, const Argument &) = nullptr;
    std::string_view value; /* what --help calls the value */
    std::string_view help;  /* empty: --help leaves it out */
    Choices choices;        /* the only values there are, if so */
};

/* The rows of one front end's table, a function per form:
     using Row = OptionRow<Reading>;
     Row::flag("-c", stop_after<Action::Object>, "Compile, do not link")
   A row with a value also says what --help calls it */
template <class State> class OptionRow
{
  public:
    using Apply = void (*)(State &, const Argument &);
    using Text = std::string_view;

    static consteval Option<State> flag(Text name, Apply apply, Text help = "")
    {
        return {.name = name, .form = Form::Flag, .apply = apply, .help = help};
    }
    static consteval Option<State> toggle(Text name, Apply apply,
                                          Text help = "")
    {
        return {
            .name = name, .form = Form::Toggle, .apply = apply, .help = help};
    }
    static consteval Option<State> joined(Text name, Apply apply,
                                          Text value = "", Text help = "")
    {
        return with_value(Form::Joined, name, apply, value, help);
    }
    static consteval Option<State>
    joined_or_empty(Text name, Apply apply, Text value = "", Text help = "")
    {
        return with_value(Form::JoinedOrEmpty, name, apply, value, help);
    }
    static consteval Option<State> separate(Text name, Apply apply,
                                            Text value = "", Text help = "")
    {
        return with_value(Form::Separate, name, apply, value, help);
    }
    static consteval Option<State>
    joined_or_separate(Text name, Apply apply, Text value = "", Text help = "")
    {
        return with_value(Form::JoinedOrSeparate, name, apply, value, help);
    }
    static consteval Option<State>
    equals_or_separate(Text name, Apply apply, Text value = "", Text help = "")
    {
        return with_value(Form::EqualsOrSeparate, name, apply, value, help);
    }

  private:
    static consteval Option<State> with_value(Form form, Text name, Apply apply,
                                              Text value, Text help)
    {
        return {.name = name,
                .form = form,
                .apply = apply,
                .value = value,
                .help = help};
    }
};

/* ---- the table ---- */

/* a row of one table: its index there */
enum class OptionId : uint16_t {};

/* The row a word is written by.  No option: no row fits */
template <class State> struct OptionMatch {
    const Option<State> *option = nullptr;
    OptionId id = {};
    Argument argument;
    bool value_is_next_word = false;
};

template <class State, size_t N> class OptionTable
{
  public:
    consteval explicit OptionTable(const std::array<Option<State>, N> &given)
        : rows(given)
    {
        for (size_t row = 0; row < N; row++) {
            spelling_add(row, true);
            if (rows[row].form == Form::Toggle)
                spelling_add(row, false);
        }
        std::sort(spellings.begin(), spellings.begin() + count,
                  spelling_before);
        for (size_t i = 1; i < count; i++) {
            if (spellings[i].view() == spellings[i - 1].view())
                two_rows_have_one_spelling();
            /* what it begins with is the one before it, or in its chain */
            size_t shorter = i - 1;
            while (shorter != none &&
                   !spellings[i].view().starts_with(spellings[shorter].view()))
                shorter = spellings[shorter].shorter;
            spellings[i].shorter = static_cast<uint16_t>(shorter);
        }
    }

    /* the row of an option, by any of its spellings */
    consteval OptionId id(std::string_view spelling) const
    {
        for (size_t i = 0; i < count; i++)
            if (spellings[i].view() == spelling)
                return OptionId{spellings[i].row};
        no_option_has_this_spelling();
        return {};
    }

    /* by the longest spelling that `word` begins with and whose form fits: so
       -Wl,x is not a warning called "l,x" */
    OptionMatch<State> match(std::string_view word) const
    {
        /* All spellings between a prefix of `word` and `word` begin with that
           prefix, so the last one not after `word` has it in its chain */
        const Spelling *begin = spellings.data();
        const Spelling *after =
            std::upper_bound(begin, begin + count, word, word_before);
        size_t i =
            after == begin ? none : static_cast<size_t>(after - begin) - 1;
        for (; i != none; i = spellings[i].shorter) {
            if (!word.starts_with(spellings[i].view()))
                continue;
            const OptionMatch<State> found = match_form(spellings[i], word);
            if (found.option)
                return found;
        }
        return {};
    }

    constexpr const std::array<Option<State>, N> &all() const
    {
        return rows;
    }

  private:
    static constexpr uint16_t none = UINT16_MAX;

    struct Spelling {
        std::array<char, 38> text{};
        uint8_t size = 0;
        bool on = true;
        uint16_t row = 0;
        uint16_t shorter = none; /* the longest other one it begins with */

        constexpr std::string_view view() const
        {
            return {text.data(), size};
        }
        constexpr void append(std::string_view part)
        {
            /* (a name too long stops the compile here) */
            for (const char c : part)
                text.at(size++) = c;
        }
    };

    static constexpr bool spelling_before(const Spelling &a, const Spelling &b)
    {
        return a.view() < b.view();
    }
    static bool word_before(std::string_view word, const Spelling &spelling)
    {
        return word < spelling.view();
    }

    /* (not constexpr: calling one while compiling is the error message) */
    static void two_rows_have_one_spelling()
    {
    }
    static void no_option_has_this_spelling()
    {
    }

    consteval void spelling_add(size_t row, bool on)
    {
        const std::string_view name = rows[row].name;
        Spelling &made = spellings[count++];
        made.row = static_cast<uint16_t>(row);
        made.on = on;
        if (on)
            return made.append(name);
        const size_t family =
            name.starts_with("-f") || name.starts_with("-m") ? 2 : 1;
        made.append(text_first(name, family));
        made.append("no-");
        made.append(text_after(name, family));
    }

    OptionMatch<State> match_form(const Spelling &spelling,
                                  std::string_view word) const
    {
        const Option<State> &option = rows[spelling.row];
        const std::string_view rest = text_after(word, spelling.size);
        const OptionMatch<State> no_match;
        OptionMatch<State> match = {
            .option = &option,
            .id = OptionId{spelling.row},
            .argument = {.word = word, .value = rest, .on = spelling.on}};
        switch (option.form) {
        case Form::Flag:
        case Form::Toggle:
            return rest.empty() ? match : no_match;
        case Form::Joined:
            return !rest.empty() || word.ends_with('=') ? match : no_match;
        case Form::JoinedOrEmpty:
            return match;
        case Form::Separate:
            match.value_is_next_word = true;
            return rest.empty() ? match : no_match;
        case Form::JoinedOrSeparate:
            match.value_is_next_word = rest.empty();
            return match;
        case Form::EqualsOrSeparate:
            match.value_is_next_word = rest.empty();
            if (!rest.empty() && rest.front() != '=')
                return no_match;
            if (!rest.empty())
                match.argument.value = text_after(rest, 1);
            return match;
        }
        return no_match;
    }

    std::array<Option<State>, N> rows;
    std::array<Spelling, 2 * N> spellings{};
    size_t count = 0;
};

/* Which options of a table with N rows a command had */
template <size_t N> class OptionSet
{
  public:
    void add(OptionId id)
    {
        given[static_cast<size_t>(id)] = true;
    }
    bool has(OptionId id) const
    {
        return given[static_cast<size_t>(id)];
    }

  private:
    std::array<bool, N> given{};
};

} // namespace command
#endif
