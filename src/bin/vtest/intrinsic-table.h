/*
 * The tables of the intrinsics (src/headers/x86-intrinsics.txt and arm-intrinsics.txt, which describe their
 * lines): what the generator of the headers and the suite that tests them read.
 */
#ifndef VCC_BIN_VTEST_INTRINSIC_TABLE_H
#define VCC_BIN_VTEST_INTRINSIC_TABLE_H

#include "common/buffer.h"
#include "suite.h"

namespace vtest_suite
{

struct IntrinsicParameter {
    char *type = nullptr, *name = nullptr;
    bool constant = false;
    bool scale = false;      /* 1, 2, 4 or 8 */
    int first = 0, last = 0; /* the constant's values */
};

struct Intrinsic {
    char *name = nullptr, *result = nullptr;
    char *meaning = nullptr;
    char *note = nullptr; /* or null */
    bool half = false;    /* needs half-precision arithmetic (arm64) */
    common::vector<IntrinsicParameter> parameters;
    /* one of its parameters is a constant */
    bool macro() const
    {
        for (const IntrinsicParameter &parameter : parameters)
            if (parameter.constant)
                return true;
        return false;
    }
};

/* text to copy, or the intrinsics of one target feature */
struct IntrinsicSection {
    char *text = nullptr;
    char *target = nullptr;   /* "-": none */
    int first = 0, count = 0; /* of IntrinsicTable::intrinsics */
};

struct IntrinsicHeader {
    char *name = nullptr, *about = nullptr;
    common::vector<IntrinsicSection> sections;
};

struct IntrinsicTable {
    bool arm = false; /* rows are patterns, and may mean an instruction */
    common::vector<IntrinsicHeader> headers;
    common::vector<Intrinsic> intrinsics;
};

/* reads `text`, which it changes; null, or what is wrong with it */
char *intrinsic_table_read(char *text, IntrinsicTable *table);

/* a header's text */
char *intrinsic_header_text(const IntrinsicTable &table,
                            const IntrinsicHeader &header);

/* "TYPE NAME(PARAMETERS) = MEANING", which it changes; null, or what is wrong with it */
const char *intrinsic_read(char *line, Intrinsic *out);

/* arm-intrinsics.cpp: the rows of a pattern; and one intrinsic in C */
const char *arm_pattern_read(char *line, common::vector<Intrinsic> *out);
void arm_intrinsic_append(common::Buffer *out, const Intrinsic &intrinsic);

/* what a type of <arm_neon.h> is made of */
struct ArmType {
    char kind = 0; /* s u p f b (a bfloat16_t), or 0: another type */
    int bits = 0;  /* of an element */
    int lanes = 0; /* 0: a scalar */
    int count = 1; /* the vectors of a tuple */
    int bytes() const
    {
        return bits / 8 * (lanes ? lanes : 1);
    }
};
ArmType arm_type_of(const char *name);

} // namespace vtest_suite

#endif
