/*
 * format-check.h: clang's -Wformat for a printf format string and its
 * arguments ([impl.clang], CheckPrintfHandler), for C and C++.
 *
 * check_format reads the string and decides what is wrong; what an argument's
 * type is, where a byte of the string is written and how a warning is given
 * is the FormatClient's, one in each language's analysis.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string_view>

#include "frontend/format-conversion.h"

namespace frontend
{

/* one warning.  It is at a byte of the string, or at an argument; the
   specification's bytes [begin, end) are marked beside it */
struct FormatFinding {
    static constexpr uint32_t none = UINT32_MAX;
    /* clang's name of it */
    const char *id = "";
    const char *group = "format";
    const char *message = "";
    uint32_t begin = 0;
    uint32_t end = 0;
    uint32_t byte = none;
    uint32_t argument = none;
    /* at the byte, with the argument marked too, or the reverse */
    bool at_byte = true;
    /* what to write instead of the specification ("": nothing known) */
    const char *fix = "";
};

/* an argument after the format, by its place */
struct FormatOperand {
    FormatArgument type = FormatArgument::None;
    bool is_enumeration = false;
    /* its type is spelled by a typedef; size_t's and its like's length
       modifier ('z', 'j', 't'; 0: another) */
    bool by_typedef = false;
    char typedef_length = 0;
};

class FormatClient
{
  public:
    virtual FormatOperand operand(uint32_t argument) = 0;
    /* its type as clang names it, quoted, "'size_t' (aka 'unsigned long')";
       an enumeration's underlying type */
    virtual void name_operand(uint32_t argument, char *out, size_t size) = 0;
    /* whether the bytes are written one for one somewhere */
    virtual bool is_written(uint32_t begin, uint32_t end) = 0;
    /* whether the warning was shown */
    virtual bool report(const FormatFinding &finding) = 0;
    /* a note after it: "ll" for the length modifier at a byte */
    virtual void suggest_long_long(uint32_t byte) = 0;

  protected:
    ~FormatClient() = default;
};

struct FormatCall {
    FormatTarget target;
    /* the string, and how many arguments follow it */
    std::string_view text;
    uint32_t arguments = 0;
    /* (a function that takes a va_list has none to compare) */
    bool has_arguments = true;
};

void check_format(const FormatCall &call, FormatClient &client);

/* printf and its family: which parameter is the format and which the first
   argument, counted from 1 (format 0: no such function; first 0: a va_list) */
struct FormatPlace {
    uint8_t format = 0;
    uint8_t first = 0;
};
FormatPlace library_format_place(std::string_view name);

} // namespace frontend
