/*
 * identifier-equal.h: compare an interned identifier with a short literal without rescanning its spelling.
 *
 * Interning keeps the first 16 bytes of every name as padded words (port/intern.h), so codegen_identifier_is_equal
 * compares at most two words.  The literal's length must be a compile-time constant at the call site
 * and at most 16: use it through the macro (CODEGEN_IDENTIFIER_IS), not with a runtime length.  Header only,
 * included by codegen-internal.h.
 */
#ifndef VCC_CODEGEN_IDENTIFIER_EQUAL_H
#define VCC_CODEGEN_IDENTIFIER_EQUAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "port/intern.h"
namespace codegen
{

/* Interning already stores the first 16 bytes as padded words. Compare short
 * literal identifiers without rescanning their spelling or interning again.
 * The literal length is compile-time constant at every call site. */
static inline bool codegen_identifier_is_equal(uint32_t id, const char *literal,
                                               size_t len)
{
    uint64_t a = 0, b = 0;
    const port::Vident *v = nullptr;

    if (!id || len > 16)
        return false;
    v = &port::intern_ents[id];
    if (v->len != len)
        return false;
    size_t selected = 0;
    if (len < 8) {
        selected = len;
    } else {
        selected = 8;
    }
    memcpy(&a, literal, selected);
    if (len > 8)
        memcpy(&b, literal + 8, len - 8);
    return v->w0 == a && (len <= 8 || v->w1 == b);
}
#define CODEGEN_IDENTIFIER_IS(id, literal)                                     \
    codegen_identifier_is_equal((id), (literal), sizeof(literal) - 1)

/* the C library's _setjmp, and Microsoft's _setjmpex, which <setjmpex.h> makes setjmp */
static inline bool codegen_name_is_underscore_setjmp(uint32_t id)
{
    return CODEGEN_IDENTIFIER_IS(id, "_setjmp") ||
           CODEGEN_IDENTIFIER_IS(id, "_setjmpex");
}

/* a function of this name returns twice: the headers do not all declare it returns_twice */
static inline bool codegen_name_returns_twice(uint32_t id)
{
    return codegen_name_is_underscore_setjmp(id) ||
           CODEGEN_IDENTIFIER_IS(id, "setjmp") ||
           CODEGEN_IDENTIFIER_IS(id, "sigsetjmp") ||
           CODEGEN_IDENTIFIER_IS(id, "__sigsetjmp");
}

} // namespace codegen
#endif
