/*
 * option-table.h: a command line's options as one table, for every front end.
 *
 * Purpose: an option is one row, and the row is all there is to it: how it is
 * written, what it does and what --help says.
 *
 *     Row::toggle("wrapv", signed_overflow, "Signed overflow wraps"),
 *
 * Made from the rows when vroom is compiled, so nothing is written twice and
 * nothing is built at start:
 *   every spelling: a row has the bare name, and the table adds the dashes, -f,
 *   -no- and "="; sorted; each with a link to the longest shorter spelling it
 *   begins with; an OptionId per row, by name: options.id("MT") does not compile when there is no such option.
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
#include <initializer_list>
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
    Toggle,           /* -name and -no-name */
    Joined,           /* -nameVALUE */
    Equals,           /* -name=VALUE */
    EqualsOrEmpty,    /* -name=VALUE, -name= */
    JoinedOrEmpty,    /* -nameVALUE, -name */
    Separate,         /* -name VALUE */
    JoinedOrSeparate, /* -nameVALUE, -name VALUE */
    EqualsOrSeparate, /* -name=VALUE, -name VALUE */
    EqualsOrAlone     /* -name=VALUE, -name */
};

/* what stands between a name and its value, as --help shows it */
constexpr std::string_view form_separator(Form form)
{
    switch (form) {
    case Form::Equals:
    case Form::EqualsOrEmpty:
    case Form::EqualsOrSeparate:
    case Form::EqualsOrAlone:
        return "=";
    case Form::Separate:
    case Form::JoinedOrSeparate:
        return " ";
    case Form::Flag:
    case Form::Toggle:
    case Form::Joined:
    case Form::JoinedOrEmpty:
        break;
    }
    return "";
}

/* The dashes an option is written with.  clang and gcc have both forms of some
   options, and only one of most */
enum class Dashes : uint8_t { One, Two, Either };

/* An option as it stood on the command line */
struct Argument {
    std::string_view word; /* all of it, for messages */
    std::string_view value;
    bool on = true;               /* false: the -no- form */
    bool value_is_a_word = false; /* it stood behind the option */
};

template <class State> struct Option {
    std::string_view name;
    Form form = Form::Flag;
    /* null: accepted, and rightly without effect here (-pipe) */
    void (*apply)(State &, const Argument &) = nullptr;
    std::string_view value; /* what --help calls the value */
    std::string_view help;  /* empty: --help leaves it out */
    Dashes dashes = Dashes::One;
    Choices choices;      /* the only values there are, if so */
    bool has_off = false; /* -no-name is there too, always without a value */

    /* this row, which -no-name takes back */
    consteval Option or_off() const
    {
        Option changed = *this;
        changed.has_off = true;
        return changed;
    }

    /* this row, of -name=VALUE, with -name VALUE too */
    consteval Option or_separate() const
    {
        Option row = *this;
        row.form = Form::EqualsOrSeparate;
        return row;
    }
    /* this row, with a value that may be left out behind the "=" */
    consteval Option or_empty() const
    {
        Option changed = *this;
        changed.form = Form::EqualsOrEmpty;
        return changed;
    }
    /* this row, written with two dashes, or with one or two */
    consteval Option two_dashes() const
    {
        Option changed = *this;
        changed.dashes = Dashes::Two;
        return changed;
    }
    consteval Option either_dash() const
    {
        Option changed = *this;
        changed.dashes = Dashes::Either;
        return changed;
    }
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
    static consteval Option<State> equals(Text name, Apply apply,
                                          Text value = "", Text help = "")
    {
        return with_value(Form::Equals, name, apply, value, help);
    }
    static consteval Option<State>
    equals_or_empty(Text name, Apply apply, Text value = "", Text help = "")
    {
        return with_value(Form::EqualsOrEmpty, name, apply, value, help);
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
    static consteval Option<State>
    equals_or_alone(Text name, Apply apply, Text value = "", Text help = "")
    {
        return with_value(Form::EqualsOrAlone, name, apply, value, help);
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

/* Where a matched option's value is.  Missing is the table's to find, so that no
   row's function sees a value that is not there */
enum class ValuePlace : uint8_t { InWord, NextWord, Missing };

/* The row a word is written by.  No option: no row fits */
template <class State> struct OptionMatch {
    const Option<State> *option = nullptr;
    OptionId id = {};
    Argument argument;
    ValuePlace value = ValuePlace::InWord;
};

template <class State, size_t N> class OptionTable
{
  public:
    /* `prefix` is written before every name: "-", or "-f" for a table whose
       row "wrapv" is spelled -fwrapv and -fno-wrapv */
    consteval OptionTable(std::string_view prefix,
                          const std::array<Option<State>, N> &given)
        : before(prefix), rows(given)
    {
        for (size_t row = 0; row < N; row++) {
            const Option<State> &option = rows[row];
            if (option.name.starts_with('-'))
                a_name_has_no_dashes();
            if (option.dashes != Dashes::Two)
                spelling_add(row, {before, option.name}, true);
            if (option.dashes != Dashes::One)
                spelling_add(row, {"-", before, option.name}, true);
            if (option.form == Form::Toggle || option.has_off)
                spelling_add(row, {before, "no-", option.name}, false);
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

    /* the row of an option, by its name */
    consteval OptionId id(std::string_view name) const
    {
        size_t found = N;
        for (size_t row = 0; row < N; row++) {
            if (rows[row].name != name)
                continue;
            if (found != N)
                two_options_have_this_name();
            found = row;
        }
        if (found == N)
            no_option_has_this_name();
        return OptionId{static_cast<uint16_t>(found)};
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

    constexpr std::string_view prefix() const
    {
        return before;
    }
    /* some spelling begins with `start` */
    consteval bool has_any(std::string_view start) const
    {
        for (size_t i = 0; i < count; i++)
            if (spellings[i].view().starts_with(start))
                return true;
        return false;
    }
    /* some option is written `word` */
    consteval bool has(std::string_view word) const
    {
        for (size_t i = 0; i < count; i++)
            if (spellings[i].view() == word)
                return true;
        return false;
    }
    /* some option of `other` is written as one of this table */
    template <size_t M>
    consteval bool shares_with(const OptionTable<State, M> &other) const
    {
        for (size_t i = 0; i < count; i++)
            if (other.has(spellings[i].view()))
                return true;
        return false;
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
    static void a_name_has_no_dashes()
    {
    }
    static void two_options_have_this_name()
    {
    }
    static void no_option_has_this_name()
    {
    }

    consteval void spelling_add(size_t row,
                                std::initializer_list<std::string_view> parts,
                                bool on)
    {
        Spelling &made = spellings[count++];
        made.row = static_cast<uint16_t>(row);
        made.on = on;
        for (const std::string_view part : parts)
            made.append(part);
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
        if (!spelling.on)
            return rest.empty() ? match : no_match;
        /* the forms with "=": only the option itself, or a longer word */
        const bool has_equals = rest.starts_with('=');
        const std::string_view after_equals = text_after(rest, 1);
        switch (option.form) {
        case Form::Flag:
        case Form::Toggle:
            return rest.empty() ? match : no_match;
        case Form::Joined:
            return rest.empty() ? no_match : match;
        case Form::JoinedOrEmpty:
            return match;
        case Form::Equals:
        case Form::EqualsOrEmpty:
            if (!rest.empty() && !has_equals)
                return no_match;
            match.argument.value = after_equals;
            if (rest.empty() ||
                (after_equals.empty() && option.form == Form::Equals))
                match.value = ValuePlace::Missing;
            return match;
        case Form::EqualsOrAlone:
            if (!rest.empty() && !has_equals)
                return no_match;
            match.argument.value = after_equals;
            return match;
        case Form::Separate:
            match.value = ValuePlace::NextWord;
            return rest.empty() ? match : no_match;
        case Form::JoinedOrSeparate:
            if (rest.empty())
                match.value = ValuePlace::NextWord;
            return match;
        case Form::EqualsOrSeparate:
            if (!rest.empty() && !has_equals)
                return no_match;
            match.argument.value = after_equals;
            if (rest.empty())
                match.value = ValuePlace::NextWord;
            return match;
        }
        return no_match;
    }

    std::string_view before;
    std::array<Option<State>, N> rows;
    std::array<Spelling, 3 * N> spellings{};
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
