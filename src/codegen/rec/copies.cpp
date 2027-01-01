/* Forward copies within a known block. Liveness and target operand semantics
 * belong to the caller; this bounded transaction neither allocates nor builds
 * a second effects table. Records and policy flags may have different strides.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

bool record_copy_forward(const RecordCopyScan *s, uint32_t k, uint32_t end,
                         uint8_t t, uint8_t v)
{
    auto *records = static_cast<unsigned char *>(s->records);
    uint64_t tb = static_cast<uint64_t>(1) << t, vb = static_cast<uint64_t>(1)
                                                      << v;
    uint32_t j = 0, nrw = 0;
    static thread_local std::array<uint32_t, 256> rw;

    for (j = k + 1; j <= end; j++) {
        const unsigned char *i = records + static_cast<size_t>(j) * s->stride;
        uint16_t flags = 0;
        uint64_t r = 0, w = 0;

        if (i[s->op_offset] == s->deleted_op)
            continue;
        if (s->inspect) {
            if (!s->inspect(s->ctx, j, &r, &w))
                return false;
        } else {
            memcpy(&flags,
                   static_cast<const unsigned char *>(s->flags) +
                       static_cast<size_t>(j) * s->flags_stride,
                   sizeof(flags));
            if (flags & s->opaque_mask)
                return false;
            r = s->read[j], w = s->write[j];
        }
        if (r & tb) {
            /* Preflight every use before changing anything. The callback
			 * handles whole-record restrictions, including implicit and tied
			 * operands; there is no indirect callback for each operand field.
			 */
            if (!s->rewrite(s->ctx, j, t, v, false) || nrw == 256)
                return false;
            rw[nrw++] = j;
        }
        if ((w & tb) || (s->live && !(s->live[j] & tb)))
            break;
        if (w & vb)
            return false;
    }
    if (j > end)
        return false;
    for (uint32_t q = 0; q < nrw; q++) {
        s->rewrite(s->ctx, rw[q], t, v, true);
        if (s->read)
            s->read[rw[q]] = (s->read[rw[q]] & ~tb) | vb;
    }
    if (s->live)
        for (uint32_t q = k; nrw && q < rw[nrw - 1]; q++)
            s->live[q] |= vb;
    records[static_cast<size_t>(k) * s->stride + s->op_offset] = s->deleted_op;
    return true;
}
} // namespace codegen

} // extern "C++"
