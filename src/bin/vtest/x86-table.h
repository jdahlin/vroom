/*
 * The table of the x86 intrinsics (src/headers/x86-intrinsics.txt, which describes its lines): what the
 * generator of the headers and the suite that tests them read.
 */
#ifndef VCC_BIN_VTEST_X86_TABLE_H
#define VCC_BIN_VTEST_X86_TABLE_H

#include "suite.h"

namespace vtest_suite
{

struct X86Parameter {
    char *type = nullptr, *name = nullptr;
    int bits = 0; /* a constant of so many bits; 0: a value */
    bool scale = false;
    bool constant() const
    {
        return bits || scale;
    }
};

struct X86Intrinsic {
    char *name = nullptr, *result = nullptr;
    char *meaning = nullptr;
    char *note = nullptr; /* or null */
    common::vector<X86Parameter> parameters;
    /* its last parameter is a constant: a macro */
    bool macro() const
    {
        return !parameters.empty() &&
               parameters[parameters.size() - 1].constant();
    }
};

/* text to copy, or the intrinsics of one target feature */
struct X86Section {
    char *text = nullptr;
    char *target = nullptr;   /* "-": none */
    int first = 0, count = 0; /* of X86Table::intrinsics */
};

struct X86Header {
    char *name = nullptr, *about = nullptr;
    common::vector<X86Section> sections;
};

struct X86Table {
    common::vector<X86Header> headers;
    common::vector<X86Intrinsic> intrinsics;
};

/* reads `text`, which it changes; null, or what is wrong with it */
char *x86_table_read(char *text, X86Table *table);

/* a header's text */
char *x86_header_text(const X86Table &table, const X86Header &header);

} // namespace vtest_suite

#endif
