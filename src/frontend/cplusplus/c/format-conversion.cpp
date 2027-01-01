/*
 * format-conversion.cpp: frontend/format-conversion.h's answers.
 */
#include <stdio.h>

#include "frontend/format-conversion.h"
#include "frontend/pp/pp.h"

namespace frontend
{

namespace
{

using enum FormatArgument;

/* the type a conversion expects: `type`, or a pointer to it, by `name` when
   it is known by another */
struct Expected {
    FormatArgument type = None;
    bool pointer = false;
    const char *name = "";
    bool bad_length = false;
    /* wint_t's argument is compared after the promotions */
    bool promoted = false;
};

bool is_one_of(char c, std::string_view set)
{
    return set.contains(c);
}

const char *type_name(FormatArgument type)
{
    switch (type) {
    case Char:
        return "char";
    case SignedChar:
        return "signed char";
    case UnsignedChar:
        return "unsigned char";
    case Short:
        return "short";
    case UnsignedShort:
        return "unsigned short";
    case Int:
        return "int";
    case UnsignedInt:
        return "unsigned int";
    case Long:
        return "long";
    case UnsignedLong:
        return "unsigned long";
    case LongLong:
        return "long long";
    case UnsignedLongLong:
        return "unsigned long long";
    case Double:
        return "double";
    case LongDouble:
        return "long double";
    case PointerVoid:
        return "void";
    default:
        return "";
    }
}

/* (the signed and the unsigned type of one size are neighbours) */
FormatArgument signed_of(FormatArgument type)
{
    switch (type) {
    case UnsignedShort:
        return Short;
    case UnsignedInt:
        return Int;
    case UnsignedLong:
        return Long;
    case UnsignedLongLong:
        return LongLong;
    default:
        return type;
    }
}

bool is_integer(FormatArgument type)
{
    return type >= Bool && type <= UnsignedLongLong;
}

/* the integer a length modifier names, of a signed or an unsigned
   conversion; none for 'w' */
Expected integer_expected(const FormatTarget &target, std::string_view length,
                          bool is_signed)
{
    FormatArgument unsigned_ = UnsignedInt;
    const char *name = "";
    const char *signed_name = "";
    bool bad = false;
    if (length == "hh") {
        if (is_signed)
            return {.type = Char};
        return {.type = UnsignedChar};
    }
    if (length == "h") {
        unsigned_ = UnsignedShort;
    } else if (length == "l") {
        unsigned_ = UnsignedLong;
    } else if (length == "ll" || length == "q" || length == "L") {
        unsigned_ = UnsignedLongLong;
    } else if (length == "j") {
        unsigned_ = target.intmax;
        name = "uintmax_t";
        signed_name = "intmax_t";
    } else if (length == "z") {
        unsigned_ = target.size;
        name = "size_t";
        signed_name = "signed size_t";
    } else if (length == "t") {
        unsigned_ = target.size;
        name = "unsigned ptrdiff_t";
        signed_name = "ptrdiff_t";
    } else if (length == "I32" ||
               (length == "I" && target.pointers_of_32_bits)) {
        name = "unsigned __int32";
        signed_name = "__int32";
        bad = !target.windows;
    } else if (length == "I64" || length == "I") {
        unsigned_ = UnsignedLongLong;
        name = "unsigned __int64";
        signed_name = "__int64";
        bad = !target.windows;
    } else if (!length.empty()) {
        return {.bad_length = true};
    }
    if (is_signed)
        return {.type = signed_of(unsigned_),
                .name = signed_name,
                .bad_length = bad};
    return {.type = unsigned_, .name = name, .bad_length = bad};
}

/* %c, %C, %s and %S: a character or a string, wide or not */
Expected character_expected(const FormatTarget &target, std::string_view length,
                            char conversion)
{
    bool string = conversion == 's' || conversion == 'S';
    bool capital = conversion == 'C' || conversion == 'S';
    bool narrow = target.windows && length == "h";
    bool wide = length == "l" || length == "w";
    bool bad = !length.empty() && !narrow;
    if (length == "l")
        bad = capital;
    if (length == "w")
        bad = !target.windows;
    if (string && !narrow && (wide || capital))
        return {.type = target.wchar,
                .pointer = true,
                .name = "wchar_t",
                .bad_length = bad};
    if (string)
        return {.type = Char, .pointer = true, .bad_length = bad};
    if (capital && !narrow)
        return {.type = target.wchar, .name = "wchar_t", .bad_length = bad};
    if (wide)
        return {.type = target.wint,
                .name = "wint_t",
                .bad_length = bad,
                .promoted = true};
    if (length.empty() || narrow)
        return {.type = Int, .bad_length = bad};
    return {.bad_length = true};
}

Expected expected_by(const FormatTarget &target, std::string_view length,
                     char conversion)
{
    if (is_one_of(conversion, "cCsS"))
        return character_expected(target, length, conversion);
    if (conversion == 'p')
        return {.type = PointerVoid,
                .pointer = true,
                .bad_length = !length.empty()};
    if (is_one_of(conversion, "fFeEgGaA")) {
        if (length == "L")
            return {.type = LongDouble};
        return {.type = Double, .bad_length = !length.empty() && length != "l"};
    }
    if (conversion == 'n') {
        if (length == "hh")
            return {.type = SignedChar, .pointer = true};
        if (length == "L" || length.starts_with("I"))
            return {.bad_length = true};
        Expected to = integer_expected(target, length, true);
        to.pointer = to.type != None;
        return to;
    }
    Expected number =
        integer_expected(target, length, is_one_of(conversion, "diDbB"));
    /* (GNU's "%Ld") */
    if (length == "L")
        number.bad_length =
            target.darwin || target.windows || is_one_of(conversion, "bB");
    /* (Microsoft's has no binary conversion) */
    if (length.starts_with("I") && is_one_of(conversion, "bB"))
        number.bad_length = true;
    return number;
}

/* whether a pointer `argument` points to what `to` does */
bool pointer_matches(const FormatTarget &target, const Expected &to,
                     FormatArgument argument, char conversion)
{
    if (conversion == 'p')
        return is_format_pointer(argument);
    bool characters = argument == PointerChar ||
                      argument == PointerSignedChar ||
                      argument == PointerUnsignedChar;
    if (*to.name == 'w') {
        /* (the type itself: no other of its size) */
        if (target.cplusplus)
            return argument == PointerWchar;
        return (to.type == Int && argument == PointerInt) ||
               (to.type == UnsignedInt && argument == PointerUnsignedInt);
    }
    switch (to.type) {
    case Char:
        return characters || argument == PointerConstChar;
    case SignedChar:
        return characters;
    case Short:
        return characters || argument == PointerShort;
    case Int:
        return argument == PointerInt || argument == PointerUnsignedInt;
    case Long:
        return argument == PointerLong;
    default:
        return argument == PointerLongLong;
    }
}

bool integer_matches(const Expected &to, FormatArgument argument)
{
    bool small = argument >= Bool && argument <= UnsignedInt;
    if (to.promoted) {
        if (argument == to.type)
            return true;
        argument = std::max(argument, Int);
        return argument == to.type ||
               (argument == Int && to.type == UnsignedInt);
    }
    switch (to.type) {
    case Char:
    case UnsignedChar:
        return small && argument != Short && argument != UnsignedShort;
    case Short:
    case UnsignedShort:
    case Int:
    case UnsignedInt:
        return small;
    default:
        return signed_of(argument) == signed_of(to.type);
    }
}

bool matches(const FormatTarget &target, const Expected &to,
             FormatArgument argument, char conversion)
{
    if (to.pointer)
        return pointer_matches(target, to, argument, conversion);
    if (to.type == Double)
        return argument == Float || argument == Double;
    if (to.type == LongDouble)
        return argument == LongDouble;
    return is_integer(argument) && integer_matches(to, argument);
}

/* the length modifier and the conversion that print `argument` */
void write_instead(const FormatTarget &target, FormatArgument argument,
                   char conversion, std::array<char, 4> &out)
{
    const char *length = "";
    bool number = is_one_of(conversion, "diouxXbBDOU");
    bool is_signed = argument == signed_of(argument) &&
                     argument != UnsignedChar &&
                     (argument != Char || target.char_is_signed);
    switch (argument) {
    case Char:
    case SignedChar:
    case UnsignedChar:
        if (!number) {
            out = {'c'};
            return;
        }
        length = "hh";
        break;
    case Short:
    case UnsignedShort:
        length = "h";
        break;
    case Int:
    case UnsignedInt:
        if (conversion == 'c') {
            out = {'c'};
            return;
        }
        break;
    case Long:
    case UnsignedLong:
        length = "l";
        break;
    case LongLong:
    case UnsignedLongLong:
        length = "ll";
        break;
    case LongDouble:
        length = "L";
        [[fallthrough]];
    case Float:
    case Double:
        if (!is_one_of(conversion, "fFeEgGaA"))
            conversion = 'f';
        snprintf(out.data(), out.size(), "%s%c", length, conversion);
        return;
    case PointerChar:
    case PointerConstChar:
    case PointerSignedChar:
    case PointerUnsignedChar:
        out = {'s'};
        return;
    default:
        return;
    }
    if (is_signed && !is_one_of(conversion, "diDoxXbBO"))
        conversion = 'd';
    if (!is_signed && !is_one_of(conversion, "uUoxXbBO"))
        conversion = 'u';
    snprintf(out.data(), out.size(), "%s%c", length, conversion);
}

} // namespace

FormatTarget format_target(int target, bool cplusplus, bool unsigned_char)
{
    FormatTarget t{.cplusplus = cplusplus,
                   .char_is_signed = !unsigned_char,
                   .darwin = target == pp::PpDarwin,
                   .windows = target == pp::PpWin64 || target == pp::PpWinArm64,
                   .pointers_of_32_bits = target == pp::PpWasm32};
    if (t.windows) {
        t.wchar = t.wint = UnsignedShort;
        t.size = t.intmax = UnsignedLongLong;
    }
    if (target == pp::PpLinuxAarch64)
        t.wchar = UnsignedInt;
    if (t.darwin)
        t.wint = Int;
    if (target == pp::PpWasm32 || target == pp::PpWasm64) {
        t.wint = Int;
        t.intmax = UnsignedLongLong;
    }
    return t;
}

FormatAnswer format_answer(const FormatTarget &target, std::string_view length,
                           char conversion, FormatArgument argument)
{
    FormatAnswer answer;
    if (!is_one_of(conversion, "diouxXbBcspfFeEgGaAnCS") &&
        (!target.darwin || !is_one_of(conversion, "DOU"))) {
        answer.unknown = true;
        return answer;
    }
    Expected to = expected_by(target, length, conversion);
    answer.bad_length = to.bad_length;
    if (to.type == None || argument == None)
        return answer;
    if (argument == Bool && conversion == 'c') {
        answer.verdict = FormatAnswer::Verdict::BooleanAsCharacter;
        return answer;
    }
    if (matches(target, to, argument, conversion))
        return answer;
    answer.verdict = FormatAnswer::Verdict::Mismatch;
    const char *star = "";
    if (to.pointer)
        star = " *";
    const char *type = type_name(to.type);
    /* (wchar_t is C++'s own type) */
    if (!*to.name)
        snprintf(answer.expected.data(), answer.expected.size(), "'%s%s'", type,
                 star);
    else if (target.cplusplus && std::string_view(to.name) == "wchar_t")
        snprintf(answer.expected.data(), answer.expected.size(), "'%s%s'",
                 to.name, star);
    else
        snprintf(answer.expected.data(), answer.expected.size(),
                 "'%s%s' (aka '%s%s')", to.name, star, type, star);
    if (conversion != 'n')
        write_instead(target, argument, conversion, answer.instead);
    return answer;
}

} // namespace frontend
