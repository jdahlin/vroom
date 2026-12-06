/*
 * mangling/encoder.cpp: the encoder's candidate table and its marks
 * (mangling-internal.h); the bytes are frontend/itanium/writer.h's
 * (doc/PLAN-mangling.md).
 */
#include "mangling-internal.h"

namespace cplusplus
{

ItaniumEncoder::Mark ItaniumEncoder::position() const
{
    return {.bytes = out->n, .candidates = candidates.size()};
}

void ItaniumEncoder::rewind(Mark m)
{
    out->n = m.bytes;
    candidates.resize(m.candidates);
}

} // namespace cplusplus
