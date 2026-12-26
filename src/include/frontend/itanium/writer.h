/*
 * frontend/itanium/writer.h: the bytes of an Itanium C++ ABI mangled name,
 * shared by the C++ front end's mangler (frontend/cplusplus/abi/itanium/
 * mangling/) and the C front end's overloadable functions
 * (frontend/c/mangle.cpp).  The tables beside it are the one place each
 * letter is spelled: operators.inc ([abi:mangling-operator]),
 * builtin-types.inc ([abi:mangling-builtin]) and productions.inc (every
 * other terminal, by production).  The writer reads no front end's types;
 * what the letters mean is the mangler's to decide.
 */
#ifndef VCC_FRONTEND_ITANIUM_WRITER_H
#define VCC_FRONTEND_ITANIUM_WRITER_H

#include "common/buffer.h"
#include "common/format.h"
#include "common/int128.h"
#include <array>
#include <stdint.h>
#include <string.h>

namespace itanium
{

/* the terminals of productions.inc */
enum class Terminal : uint8_t {
#define ITANIUM_TERMINAL(name, code) name,
#include "productions.inc"
#undef ITANIUM_TERMINAL
};

/* the operators of operators.inc */
enum class OperatorName : uint8_t {
#define ITANIUM_OPERATOR(name, code, arity, token) name,
#include "operators.inc"
#undef ITANIUM_OPERATOR
    None
};

/* the builtin types of builtin-types.inc, by the C++ front end's
   fundamental_type names */
enum class Builtin : uint8_t {
#define ITANIUM_BUILTIN_TYPE(type, code) type,
#include "builtin-types.inc"
#undef ITANIUM_BUILTIN_TYPE
    None
};

inline const char *code(Terminal t)
{
    static constexpr const char *const codes[] = {
#define ITANIUM_TERMINAL(name, code) code,
#include "productions.inc"
#undef ITANIUM_TERMINAL
    };
    return codes[static_cast<size_t>(t)];
}

inline const char *code(OperatorName o)
{
    static constexpr const char *const codes[] = {
#define ITANIUM_OPERATOR(name, code, arity, token) code,
#include "operators.inc"
#undef ITANIUM_OPERATOR
    };
    return codes[static_cast<size_t>(o)];
}

inline const char *code(Builtin b)
{
    static constexpr const char *const codes[] = {
#define ITANIUM_BUILTIN_TYPE(type, code) code,
#include "builtin-types.inc"
#undef ITANIUM_BUILTIN_TYPE
    };
    return codes[static_cast<size_t>(b)];
}

/* the writer: terminals, numbers, <source-name>s, <seq-id>s and
   <substitution>s appended to a buffer */
class Writer
{
  public:
    explicit Writer(common::Buffer *out) : out(out)
    {
    }
    void write(Terminal t)
    {
        common::buffer_string_append(out, code(t));
    }
    void write(OperatorName o)
    {
        common::buffer_string_append(out, code(o));
    }
    void write(Builtin b)
    {
        common::buffer_string_append(out, code(b));
    }
    /* [abi:mangle.number] <number> ::= [n] <non-negative decimal integer> */
    void number(uint64_t n)
    {
        common::buffer_format_append(out, "%llu",
                                     static_cast<unsigned long long>(n));
    }
    void value_number(bool negative, uint64_t magnitude)
    {
        if (negative)
            write(Terminal::NNegative);
        number(magnitude);
    }
    /* ... of up to 128 bits */
    void value_number(bool negative, common::UInt128 magnitude)
    {
        if (negative)
            write(Terminal::NNegative);
        std::array<char, 40> digits{};
        size_t at = digits.size();
        do {
            digits[--at] =
                static_cast<char>('0' + static_cast<int>(magnitude % 10));
            magnitude /= 10;
        } while (magnitude);
        common::buffer_append(out, digits.data() + at, digits.size() - at);
    }
    void signed_number(int64_t n)
    {
        auto magnitude = static_cast<uint64_t>(n);
        if (n < 0)
            magnitude = 0 - magnitude;
        value_number(n < 0, magnitude);
    }
    /* [abi:mangling.literal] a floating literal's digits */
    void hexadecimal(uint64_t bits, int digits)
    {
        common::buffer_format_append(out, "%0*llx", digits,
                                     static_cast<unsigned long long>(bits));
    }
    /* [abi:mangle.name] <source-name> ::= <positive length number> <identifier> */
    void source_name(const char *bytes, size_t length)
    {
        number(length);
        common::buffer_append(out, bytes, length);
    }
    void source_name(const char *identifier)
    {
        source_name(identifier, strlen(identifier));
    }
    /* the [<number>] _ of several productions: nothing before the _ for
       the first (n 0), n - 1 for another (T_, T0_, Ut_, Ut0_, ...) */
    void ordinal_underscore(uint64_t n)
    {
        if (n)
            number(n - 1);
        write(Terminal::Underscore);
    }
    /* [abi:mangling-scope] <discriminator> ::= _ <non-negative number>,
       and __ <number> _ for one of 10 or more */
    void discriminator(uint64_t n)
    {
        if (n < 10) {
            write(Terminal::Underscore);
            number(n);
            return;
        }
        write(Terminal::LongDiscriminator);
        number(n);
        write(Terminal::Underscore);
    }
    /* [abi:mangle.seq-id] <seq-id> ::= <0-9A-Z>+, base 36, no leading 0 */
    void seq_id(size_t n)
    {
        char digits[16];
        size_t count = 0;
        do {
            auto d = static_cast<unsigned>(n % 36);
            char c = static_cast<char>('0' + d);
            if (d >= 10)
                c = static_cast<char>('A' + d - 10);
            digits[count++] = c;
            n /= 36;
        } while (n);
        while (count)
            common::buffer_append(out, &digits[--count], 1);
    }
    /* [abi:mangling-compression] <substitution> ::= S_ | S <seq-id> _, of
       candidate i: S_ the first, S <i-1 in base 36> _ another */
    void substitution(size_t i)
    {
        write(Terminal::SSubstitution);
        if (i)
            seq_id(i - 1);
        write(Terminal::Underscore);
    }
    /* a symbol that is not mangled: its identifier as it is */
    void unmangled(const char *bytes, size_t length)
    {
        common::buffer_append(out, bytes, length);
    }
    /* what is written after `written()` was read is taken back */
    size_t written() const
    {
        return out->n;
    }
    void rewind(size_t to)
    {
        out->n = to;
    }

  protected:
    common::Buffer *out;
};

} // namespace itanium

#endif
