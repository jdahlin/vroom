/*
 * format-string.cpp: frontend/format-check.h: a printf format string read, and
 * compared with its arguments.
 */
#include <algorithm>
#include <array>
#include <stdio.h>
#include <string.h>

#include "frontend/format-check.h"

namespace frontend
{

namespace
{

constexpr uint32_t none = FormatFinding::none;
constexpr uint32_t most_arguments = 256;

/* a field width or precision: bytes [begin, end), a '*' among them or a
   number; `position` is the n - 1 of "*n$" */
struct Amount {
    uint32_t begin = 0, end = 0;
    uint32_t star = none;
    uint32_t position = none;
    uint32_t value = 0;
};

/* the flags, in the order clang writes them */
enum class Flag : uint8_t { Minus, Plus, Space, Hash, Zero, Quote };
constexpr size_t flag_count = 6;
template <class T> struct FlagArray {
    std::array<T, flag_count> of;
    constexpr T &operator[](Flag flag)
    {
        return of[static_cast<size_t>(flag)];
    }
    constexpr const T &operator[](Flag flag) const
    {
        return of[static_cast<size_t>(flag)];
    }
};
using enum Flag;
constexpr std::string_view flag_characters = "-+ #0'";
constexpr std::string_view flag_character(Flag flag)
{
    return {&flag_characters[static_cast<size_t>(flag)], 1};
}
/* the conversions each has a meaning with */
constexpr FlagArray<std::string_view> flag_conversions = {
    {"diouxXbBcspfFeEgGaADOU", "difFeEgGaAD", "difFeEgGaAD", "oxXbBaAeEfFgGO",
     "diouxXbBaAeEfFgGDOU", "diufFgGDU"}};

struct Specification {
    uint32_t begin = 0, end = 0;
    uint32_t position = none; /* n$: n - 1 */
    FlagArray<uint32_t> flags = {{none, none, none, none, none, none}};
    Amount width, precision;
    std::string_view length;
    uint32_t length_at = 0;
    uint32_t conversion_at = 0;
    char conversion = 0;

    bool has(Flag flag) const
    {
        return flags[flag] != none;
    }
    /* ('.' alone is no precision) */
    bool has_precision() const
    {
        return precision.end > precision.begin + 1;
    }
};

bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

class Checker
{
  public:
    Checker(const FormatCall &call, FormatClient &client)
        : call(call), client(client)
    {
    }
    void run();

  private:
    /* what a step found: go on with the string, or leave the rest of it */
    enum class Next : uint8_t { Specification, Stop };

    const FormatCall &call;
    FormatClient &client;
    uint32_t at = 0;
    Specification s;
    enum class Order : uint8_t { Unknown, Successive, Positional };
    Order order = Order::Unknown;
    uint32_t next_argument = 0;
    std::array<uint64_t, most_arguments / 64> used{};

    bool ended() const
    {
        return at >= call.text.size();
    }
    char here() const
    {
        if (ended())
            return 0;
        return call.text[at];
    }
    bool take(char c)
    {
        if (ended() || here() != c)
            return false;
        at++;
        return true;
    }
    void use(uint32_t argument)
    {
        used[argument / 64] |= uint64_t{1} << (argument % 64);
    }
    uint32_t number();
    bool read_amount(Amount &amount);
    bool read();
    void read_length();
    /* about the specification */
    bool warn(FormatFinding finding);
    Next unknown_conversion();
    Next check_amount(const Amount &amount, bool is_precision);
    void check_flags();
    void check_length();
    Next check_argument();
    void mismatch(uint32_t argument, const FormatOperand &operand,
                  const FormatAnswer &answer);
    void write_fix(std::string_view instead, bool characters,
                   std::array<char, 64> &out) const;
    Next check();
};

/* a run of digits (0: none, or none that counts) */
uint32_t Checker::number()
{
    uint32_t value = 0;
    while (is_digit(here())) {
        if (value < 100000)
            value = value * 10 + static_cast<uint32_t>(here() - '0');
        at++;
    }
    return value;
}

/* false: a "*n" without its '$', which the checker leaves alone */
bool Checker::read_amount(Amount &amount)
{
    uint32_t star = at;
    if (!take('*')) {
        amount.value = number();
        return true;
    }
    amount.star = star;
    if (!is_digit(here()))
        return true;
    uint32_t n = number();
    if (!n || !take('$'))
        return false;
    amount.position = n - 1;
    return true;
}

void Checker::read_length()
{
    s.length_at = at;
    char c = here();
    if (c && std::string_view("qwjztL").contains(c)) {
        at++;
    } else if (take('I')) {
        std::string_view rest = call.text;
        rest.remove_prefix(at);
        if (rest.starts_with("32") || rest.starts_with("64"))
            at += 2;
    } else if (take('h')) {
        take('h');
    } else if (take('l')) {
        take('l');
    }
    s.length = {call.text.data() + s.length_at, at - s.length_at};
}

/* the specification at the '%' here; false: nothing more to check */
bool Checker::read()
{
    s = {};
    s.begin = at;
    at++;
    uint32_t start = at;
    uint32_t n = number();
    if (at > start && take('$')) {
        if (!n)
            return false;
        s.position = n - 1;
    } else {
        at = start;
    }
    while (!ended()) {
        size_t flag = flag_characters.find(here());
        if (flag == std::string_view::npos)
            break;
        s.flags[static_cast<Flag>(flag)] = at++;
    }
    s.width.begin = at;
    if (!read_amount(s.width))
        return false;
    s.width.end = at;
    s.precision.begin = at;
    if (take('.') && !read_amount(s.precision))
        return false;
    s.precision.end = at;
    read_length();
    if (ended()) {
        s.end = at;
        if (client.is_written(s.begin, s.end))
            warn({.id = "warn_printf_incomplete_specifier",
                  .group = "format",
                  .message = "incomplete format specifier",
                  .byte = s.begin});
        return false;
    }
    s.conversion_at = at;
    s.conversion = here();
    s.end = ++at;
    return s.conversion != 0 && client.is_written(s.begin, s.end);
}

bool Checker::warn(FormatFinding finding)
{
    finding.begin = s.begin;
    finding.end = s.end;
    return client.report(finding);
}

/* (clang takes its argument as used: without "n$", the first) */
Checker::Next Checker::unknown_conversion()
{
    auto c = static_cast<unsigned char>(s.conversion);
    if (c >= 0x7f || s.width.star != none || s.precision.star != none)
        return Next::Stop;
    std::array<char, 48> message;
    if (c < 0x20)
        snprintf(message.data(), message.size(),
                 "invalid conversion specifier '\\x%02x'", c);
    else
        snprintf(message.data(), message.size(),
                 "invalid conversion specifier '%c'", c);
    warn({.id = "warn_format_invalid_conversion",
          .group = "format-invalid-specifier",
          .message = message.data(),
          .byte = s.conversion_at});
    uint32_t argument = 0;
    if (s.position != none)
        argument = s.position;
    if (!call.has_arguments || argument >= call.arguments)
        return Next::Stop;
    use(argument);
    return Next::Specification;
}

/* a '*' takes an int */
Checker::Next Checker::check_amount(const Amount &amount, bool is_precision)
{
    if (amount.star == none)
        return Next::Specification;
    bool positional = amount.position != none;
    if (positional != (order == Order::Positional))
        return Next::Stop;
    if (!call.has_arguments)
        return Next::Specification;
    /* (clang's place: of "*n$" the '*' or the '.' before it) */
    uint32_t byte = amount.star;
    uint32_t argument = amount.position;
    if (!positional) {
        argument = next_argument++;
        if (!is_precision)
            byte++;
    } else if (is_precision) {
        byte--;
    }
    const char *what = "width";
    const char *written = "*";
    if (is_precision) {
        what = "precision";
        written = ".*";
    }
    std::array<char, 400> message;
    if (argument >= call.arguments) {
        snprintf(message.data(), message.size(),
                 "'%s' specified field %s is missing a matching 'int' argument",
                 written, what);
        warn({.id = "warn_printf_asterisk_missing_arg",
              .group = "format",
              .message = message.data(),
              .byte = byte});
        return Next::Stop;
    }
    use(argument);
    FormatOperand operand = client.operand(argument);
    if (operand.type == FormatArgument::None)
        return Next::Stop;
    if (format_answer(call.target, "", 'd', operand.type).verdict !=
        FormatAnswer::Verdict::Mismatch)
        return Next::Specification;
    std::array<char, 300> type;
    if (operand.type == FormatArgument::Float)
        snprintf(type.data(), type.size(), "'double'");
    else
        client.name_operand(argument, type.data(), type.size());
    snprintf(message.data(), message.size(),
             "field %s should have type 'int', but argument has type %s", what,
             type.data());
    client.report({.id = "warn_printf_asterisk_wrong_type",
                   .group = "format",
                   .message = message.data(),
                   .begin = s.begin,
                   .end = s.end,
                   .byte = byte,
                   .argument = argument});
    return Next::Stop;
}

/* flags, width and precision without a meaning, in clang's order */
void Checker::check_flags()
{
    char c = s.conversion;
    std::array<char, 128> message;
    if (s.width.begin != s.width.end && c == 'n') {
        uint32_t byte = s.width.begin;
        if (s.width.star != none)
            byte++;
        warn(
            {.id = "warn_printf_nonsensical_optional_amount",
             .group = "format",
             .message =
                 "field width used with 'n' conversion specifier, resulting in "
                 "undefined behavior",
             .byte = byte});
    }
    if (s.has_precision() &&
        !std::string_view("diouxXbBaAeEfFgGsDOU").contains(c)) {
        uint32_t byte = s.precision.begin;
        if (s.precision.star != none)
            byte = s.precision.star;
        snprintf(message.data(), message.size(),
                 "precision used with '%c' conversion specifier, resulting in "
                 "undefined behavior",
                 c);
        warn({.id = "warn_printf_nonsensical_optional_amount",
              .group = "format",
              .message = message.data(),
              .byte = byte});
    }
    char plain = c;
    if (c == 'C')
        plain = 'c';
    if (c == 'S')
        plain = 's';
    for (Flag flag : {Quote, Zero, Plus, Space, Hash, Minus}) {
        if (!s.has(flag) || flag_conversions[flag].contains(plain))
            continue;
        snprintf(message.data(), message.size(),
                 "flag '%c' results in undefined behavior with '%c' conversion "
                 "specifier",
                 flag_character(flag)[0], c);
        warn({.id = "warn_printf_nonsensical_flag",
              .group = "format",
              .message = message.data(),
              .byte = s.flags[flag]});
    }
    if (s.has(Space) && s.has(Plus))
        warn({.id = "warn_printf_ignored_flag",
              .group = "format",
              .message = "flag ' ' is ignored when flag '+' is present",
              .byte = s.flags[Space]});
    if (s.has(Zero) && s.has(Minus))
        warn({.id = "warn_printf_ignored_flag",
              .group = "format",
              .message = "flag '0' is ignored when flag '-' is present",
              .byte = s.flags[Zero]});
}

void Checker::check_length()
{
    if (!format_answer(call.target, s.length, s.conversion,
                       FormatArgument::None)
             .bad_length)
        return;
    std::array<char, 128> message;
    snprintf(message.data(), message.size(),
             "length modifier '%.*s' results in undefined behavior or no "
             "effect with '%c' conversion specifier",
             static_cast<int>(s.length.size()), s.length.data(), s.conversion);
    bool long_long = (s.length == "L" || s.length == "q") &&
                     std::string_view("diouxXbBnDOU").contains(s.conversion);
    if (warn({.id = "warn_format_nonsensical_length",
              .group = "format",
              .message = message.data(),
              .byte = s.length_at}) &&
        long_long)
        client.suggest_long_long(s.length_at);
}

/* a specification being written */
struct FixText {
    std::array<char, 64> &out;
    size_t size = 0;

    void add(std::string_view part)
    {
        size_t count = std::min(part.size(), out.size() - 1 - size);
        memcpy(out.data() + size, part.data(), count);
        size += count;
        out[size] = 0;
    }
    void add(uint32_t number)
    {
        std::array<char, 12> digits;
        snprintf(digits.data(), digits.size(), "%u", number);
        add(std::string_view(digits.data()));
    }
    void add(const Amount &amount)
    {
        if (amount.star == none) {
            add(amount.value);
            return;
        }
        add("*");
        if (amount.position != none) {
            add(amount.position + 1);
            add("$");
        }
    }
};

/*
 * clang's PrintfSpecifier::fixType and toString: the flags but '\'', width,
 * precision and the new length modifier and conversion.  One that prints
 * another kind of value loses what has no meaning with it.
 */
void Checker::write_fix(std::string_view instead, bool characters,
                        std::array<char, 64> &out) const
{
    char was = s.conversion;
    char now = instead.back();
    std::string_view decimal = "diu";
    bool same =
        was == now || (decimal.contains(was) && (now == 'd' || now == 'u'));
    FlagArray<bool> kept{};
    for (Flag flag : {Minus, Plus, Space, Hash, Zero})
        kept[flag] = s.has(flag);
    bool precision = s.has_precision();
    /* (an unsigned argument's 'd' stays by a '+') */
    if (kept[Plus] && (was == 'd' || was == 'i') && now == 'u')
        now = was;
    if (characters) {
        kept[Hash] = kept[Zero] = false;
    } else if (!same) {
        if (now == 'c')
            precision = kept[Hash] = kept[Zero] = kept[Plus] = false;
        if (now == 'd' || now == 'u')
            kept[Hash] = false;
        if (now == 'u')
            kept[Plus] = false;
    }
    FixText text{.out = out};
    text.add("%");
    if (s.position != none) {
        text.add(s.position + 1);
        text.add("$");
    }
    for (Flag flag : {Minus, Plus, Space, Hash, Zero})
        if (kept[flag])
            text.add(flag_character(flag));
    if (s.width.begin != s.width.end)
        text.add(s.width);
    if (precision) {
        text.add(".");
        text.add(s.precision);
    }
    instead.remove_suffix(1);
    text.add(instead);
    text.add(std::string_view(&now, 1));
}

void Checker::mismatch(uint32_t argument, const FormatOperand &operand,
                       const FormatAnswer &answer)
{
    std::array<char, 8> instead{};
    snprintf(instead.data(), instead.size(), "%s", answer.instead.data());
    std::string_view written(instead.data());
    bool is_number = !written.empty() &&
                     std::string_view("diouxXbB").contains(written.back());
    /* clang: a typedef's length modifier; one of a character type is an
       integer, %hhd */
    if (written == "c" && operand.by_typedef) {
        char sign = 'u';
        if (operand.type == FormatArgument::SignedChar ||
            (operand.type == FormatArgument::Char &&
             call.target.char_is_signed))
            sign = 'd';
        if (operand.type <= FormatArgument::UnsignedChar)
            snprintf(instead.data(), instead.size(), "hh%c", sign);
    } else if (operand.typedef_length && is_number) {
        snprintf(instead.data(), instead.size(), "%c%c", operand.typedef_length,
                 written.back());
    }
    std::array<char, 64> fix{};
    bool characters = operand.type >= FormatArgument::PointerChar &&
                      operand.type <= FormatArgument::PointerUnsignedChar;
    if (!written.empty())
        write_fix(instead.data(), characters, fix);
    std::array<char, 300> type;
    client.name_operand(argument, type.data(), type.size());
    const char *underlying = "";
    if (operand.is_enumeration && !operand.by_typedef)
        underlying = "underlying ";
    std::array<char, 480> message;
    snprintf(message.data(), message.size(),
             "format specifies type %s but the argument has %stype %s",
             answer.expected.data(), underlying, type.data());
    client.report({.id = "warn_format_conversion_argument_type_mismatch",
                   .group = "format",
                   .message = message.data(),
                   .begin = s.begin,
                   .end = s.end,
                   .argument = argument,
                   .at_byte = false,
                   .fix = fix.data()});
}

Checker::Next Checker::check_argument()
{
    bool positional = order == Order::Positional;
    uint32_t argument = s.position;
    if (!positional)
        argument = next_argument++;
    if (argument >= call.arguments) {
        if (!positional)
            warn({.id = "warn_printf_insufficient_data_args",
                  .group = "format-insufficient-args",
                  .message = "more '%' conversions than data arguments",
                  .byte = s.conversion_at});
        return Next::Stop;
    }
    use(argument);
    FormatOperand operand = client.operand(argument);
    FormatAnswer answer =
        format_answer(call.target, s.length, s.conversion, operand.type);
    if (answer.verdict == FormatAnswer::Verdict::Mismatch)
        mismatch(argument, operand, answer);
    if (answer.verdict == FormatAnswer::Verdict::BooleanAsCharacter) {
        std::array<char, 128> message;
        snprintf(message.data(), message.size(),
                 "using '%.*s' format specifier, but argument has boolean "
                 "value",
                 static_cast<int>(s.end - s.begin), call.text.data() + s.begin);
        client.report({.id = "warn_format_bool_as_character",
                       .group = "format",
                       .message = message.data(),
                       .begin = s.begin,
                       .end = s.end,
                       .argument = argument,
                       .at_byte = false});
    }
    return Next::Specification;
}

/* the specification just read */
Checker::Next Checker::check()
{
    /* (they take no argument) */
    if (s.conversion == '%' || s.conversion == 'm')
        return Next::Specification;
    if (format_answer(call.target, s.length, s.conversion, FormatArgument::None)
            .unknown)
        return unknown_conversion();
    Order mine = Order::Successive;
    if (s.position != none)
        mine = Order::Positional;
    if (order == Order::Unknown)
        order = mine;
    if (order != mine) {
        warn(
            {.id = "warn_format_mix_positional_nonpositional_args",
             .group = "format",
             .message =
                 "cannot mix positional and non-positional arguments in format "
                 "string",
             .byte = s.conversion_at});
        return Next::Stop;
    }
    if (check_amount(s.width, false) == Next::Stop ||
        check_amount(s.precision, true) == Next::Stop)
        return Next::Stop;
    check_flags();
    check_length();
    if (!call.has_arguments)
        return Next::Specification;
    return check_argument();
}

void Checker::run()
{
    if (call.arguments > most_arguments)
        return;
    while (!ended()) {
        if (here() != '%') {
            at++;
            continue;
        }
        if (!read() || check() == Next::Stop)
            return;
    }
    if (!call.has_arguments)
        return;
    for (uint32_t i = 0; i < call.arguments; i++) {
        if (used[i / 64] >> (i % 64) & 1)
            continue;
        client.report({.id = "warn_printf_data_arg_not_used",
                       .group = "format-extra-args",
                       .message = "data argument not used by format string",
                       .begin = 0,
                       .end = static_cast<uint32_t>(call.text.size()),
                       .argument = i,
                       .at_byte = false});
        return;
    }
}

} // namespace

void check_format(const FormatCall &call, FormatClient &client)
{
    Checker(call, client).run();
}

FormatPlace library_format_place(std::string_view name)
{
    struct Row {
        std::string_view name;
        FormatPlace place;
    };
    static constexpr auto rows = std::to_array<Row>({
        {.name = "printf", .place = {.format = 1, .first = 2}},
        {.name = "sprintf", .place = {.format = 2, .first = 3}},
        {.name = "snprintf", .place = {.format = 3, .first = 4}},
        {.name = "asprintf", .place = {.format = 2, .first = 3}},
        {.name = "fprintf", .place = {.format = 2, .first = 3}},
        {.name = "vprintf", .place = {.format = 1}},
        {.name = "vsprintf", .place = {.format = 2}},
        {.name = "vsnprintf", .place = {.format = 3}},
        {.name = "vasprintf", .place = {.format = 2}},
        {.name = "vfprintf", .place = {.format = 2}},
    });
    if (!name.ends_with("printf") || name.size() > 9)
        return {};
    for (const Row &row : rows)
        if (row.name == name)
            return row.place;
    return {};
}

} // namespace frontend
