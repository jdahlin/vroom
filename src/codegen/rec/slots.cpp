/* Exact allocation ranges for load forwarding and dead-store elimination.
 * No instruction decoding, liveness, or target operand policy lives here.
 */
#include <algorithm>
#include "common/keep-extremum.h"
#include "common/literal.h"
#include "../codegen-internal.h"
#include "common/span.h"
#include "common/fail.h"
namespace codegen
{

static void *record_slot_grow(void *p, uint32_t *cap, uint32_t n, size_t size)
{
    if (n <= *cap)
        return p;
    *cap = n * 2;
    p = realloc(p, static_cast<size_t>(*cap) * size);
    if (!p)
        common::out_of_memory();
    return p;
}

/* whether x sorts before y: by slot, offset, then size */
static bool record_slot_before(const RecordSlotRange &x,
                               const RecordSlotRange &y)
{
    if (x.id != y.id)
        return x.id < y.id;
    if (x.offset != y.offset)
        return x.offset < y.offset;
    return x.size < y.size;
}

static bool record_slot_hits(const RecordSlotCells *s, int64_t off,
                             uint32_t size)
{
    int64_t end = off + size;
    uint32_t lo = 0, hi = s->write_count;

    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;

        if (s->writes[mid].offset < end)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo > 0 && s->write_ends[lo - 1] > off;
}

VPRIV bool record_slot_begin(RecordSlotCells *s, uint32_t allocations)
{
    s->allocation_count = allocations;
    s->cell_count = s->write_count = s->count = 0;
    s->has_multi_range = false;
    s->valid = allocations > 0 && allocations <= 0x10000;
    if (!s->valid)
        return false;
    s->allocations = static_cast<RecordSlotAllocation *>(
        record_slot_grow(s->allocations, &s->allocation_capacity, allocations,
                         sizeof(*s->allocations)));
    memset(s->allocations, 0,
           static_cast<size_t>(allocations) * sizeof(*s->allocations));
    return true;
}

VPRIV void record_slot_access(RecordSlotCells *s, uint32_t id, int64_t off,
                              uint32_t size)
{
    if (!s->valid)
        return;
    if (id >= s->allocation_count || !size || off > INT64_MAX - size) {
        s->valid = false;
        return;
    }
    if (!id) {
        /* Poison classification needs the range union, not multiplicity. */
        if (s->write_count && s->writes[s->write_count - 1].offset == off &&
            s->writes[s->write_count - 1].size == size)
            return;
        s->writes = static_cast<RecordSlotRange *>(
            record_slot_grow(s->writes, &s->write_capacity, s->write_count + 1,
                             sizeof(*s->writes)));
        s->writes[s->write_count++] =
            VCC_LITERAL(RecordSlotRange, 0, off, size, false, false);
    } else {
        RecordSlotAllocation *a = &s->allocations[id];

        if (!a->state)
            a->state = 1, a->offset = off, a->size = size;
        else if (a->state == 1 && (a->offset != off || a->size != size))
            a->state = 2, s->has_multi_range = true;
    }
}

VPRIV void record_slot_escape(RecordSlotCells *s, uint32_t id)
{
    if (!s->valid)
        return;
    if (id >= s->allocation_count)
        s->valid = false;
    else
        s->allocations[id].escaped = true;
}

VPRIV void record_slot_detail(RecordSlotCells *s, uint32_t id, int64_t off,
                              uint32_t size)
{
    if (!s->valid)
        return;
    if (id >= s->allocation_count || !size || off > INT64_MAX - size) {
        s->valid = false;
        return;
    }
    if (!id || s->allocations[id].state != 2)
        return;
    s->cells = static_cast<RecordSlotRange *>(record_slot_grow(
        s->cells, &s->cell_capacity, s->cell_count + 1, sizeof(*s->cells)));
    s->cells[s->cell_count++] =
        VCC_LITERAL(RecordSlotRange, id, off, size, false, false);
}

/* Retain the first exact range only when a distinct second range appears.
 * Repeated first-range accesses need no duplicate details: finish deduplicates
 * them anyway. Unknown physical ranges still use the ordinary poison path. */
VPRIV void record_slot_collect(RecordSlotCells *s, uint32_t id, int64_t off,
                               uint32_t size)
{
    if (!id) {
        record_slot_access(s, id, off, size);
        return;
    }
    if (!s->valid)
        return;
    if (id >= s->allocation_count || !size || off > INT64_MAX - size) {
        s->valid = false;
        return;
    }
    RecordSlotAllocation *a = &s->allocations[id];
    uint8_t before = a->state;

    if (!before) {
        a->state = 1, a->offset = off, a->size = size;
        return;
    }
    if (before == 1 && a->offset == off && a->size == size)
        return;
    a->state = 2, s->has_multi_range = true;
    if (before == 1)
        record_slot_detail(s, id, a->offset, a->size);
    record_slot_detail(s, id, off, size);
}

VPRIV bool record_slot_finish(RecordSlotCells *s)
{
    uint32_t na = s->allocation_count, nm = s->cell_count;
    bool any = false;

    if (!s->valid)
        return false;
    for (uint32_t id = 1; id < na && !any; id++)
        any = s->allocations[id].state != 0;
    if (!any)
        return false;
    if (nm) {
        uint32_t u = 0;

        std::sort(s->cells, s->cells + nm, record_slot_before);
        for (auto &cell : common::vspan(s->cells, nm))
            if (!u || record_slot_before(s->cells[u - 1], cell))
                s->cells[u++] = cell;
        s->cell_count = nm = u;
        for (uint32_t k = 0, g = 0; k < nm; k = g) {
            int64_t maxend = INT64_MIN;

            for (g = k; g < nm && s->cells[g].id == s->cells[k].id; g++)
                ;
            s->allocations[s->cells[k].id].multi_begin = k,
            s->allocations[s->cells[k].id].multi_count = g - k;
            for (uint32_t q = k; q < g; q++) {
                int64_t end = s->cells[q].offset + s->cells[q].size;

                s->cells[q].bad = s->cells[q].offset < maxend ||
                                  (q + 1 < g && s->cells[q + 1].offset < end);
                common::keep_max(maxend, end);
            }
        }
    }
    if (s->write_count) {
        std::sort(s->writes, s->writes + s->write_count, record_slot_before);
        s->write_ends = static_cast<int64_t *>(
            record_slot_grow(s->write_ends, &s->write_end_capacity,
                             s->write_count, sizeof(*s->write_ends)));
        for (uint32_t k = 0; k < s->write_count; k++) {
            int64_t end = s->writes[k].offset + s->writes[k].size;

            if (k && s->write_ends[k - 1] > end) {
                s->write_ends[k] = s->write_ends[k - 1];
            } else {
                s->write_ends[k] = end;
            }
        }
    }
    s->count = na + nm;
    s->flags = static_cast<uint8_t *>(
        record_slot_grow(s->flags, &s->flag_capacity, s->count, 1));
    s->flags[0] = RecordSlotBad;
    for (uint32_t id = 1; id < na; id++) {
        const RecordSlotAllocation *a = &s->allocations[id];

        if (a->state == 1) {
            s->flags[id] = static_cast<uint8_t>(
                (s->write_count && record_slot_hits(s, a->offset, a->size)) |
                a->escaped << 1);
        } else {
            s->flags[id] = RecordSlotBad;
        }
    }
    for (uint32_t q = 0; q < nm; q++)
        s->flags[na + q] = static_cast<uint8_t>(
            (s->cells[q].bad ||
             (s->write_count &&
              record_slot_hits(s, s->cells[q].offset, s->cells[q].size))) |
            s->allocations[s->cells[q].id].escaped << 1);
    return true;
}

VPRIV uint32_t record_slot_find(const RecordSlotCells *s, uint32_t id,
                                int64_t off, uint32_t size)
{
    if (!id || id >= s->allocation_count)
        return 0;
    const RecordSlotAllocation *a = &s->allocations[id];
    if (a->state == 1) {
        if (a->offset == off && a->size == size) {
            return id;
        }
        return 0;
    }
    RecordSlotRange key = {
        .id = id, .offset = off, .size = size, .bad = false, .escaped = false};
    const RecordSlotRange *first = s->cells + a->multi_begin,
                          *last = first + a->multi_count,
                          *at = std::lower_bound(first, last, key,
                                                 record_slot_before);
    if (at != last && !record_slot_before(key, *at))
        return s->allocation_count + static_cast<uint32_t>(at - s->cells);
    return 0;
}
} // namespace codegen
