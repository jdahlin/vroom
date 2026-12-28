#ifndef VCC_CODEGEN_RECORD_SLOTS_H
#define VCC_CODEGEN_RECORD_SLOTS_H
namespace codegen
{
/* Exact memory cells, independent of instruction format and register model.
 * Allocation identities must survive stack-offset reuse. ID 0 is an untagged
 * or observable access: any intersecting cell is excluded, even for DSE.
 */
enum { RecordSlotBad = 1, RecordSlotEscaped = 2 };
struct RecordSlotRange {
    uint32_t id;
    int64_t offset;
    uint32_t size;
    bool bad, escaped;
};
struct RecordSlotAllocation {
    int64_t offset;
    uint32_t size;
    uint8_t state; /* 0: no access, 1: exact range, 2: several ranges */
    bool escaped;
    uint32_t multi_begin, multi_count;
};
struct RecordSlotCells {
    common::vector<RecordSlotAllocation> allocations;
    common::vector<RecordSlotRange> cells, writes;
    common::vector<int64_t> write_ends;
    common::vector<uint8_t> flags;
    uint32_t count = 0;
    bool has_multi_range = false, valid = false;
};
/* Reusable caller-owned scratch: begin resets facts without freeing capacity.
 * First submit all accesses and escaped allocation IDs, then submit details
 * for multi-range allocations (the caller may replay all accesses). Finish
 * resolves overlaps; find returns a cell index, including BAD cells.
 */
VPRIV bool record_slot_begin(RecordSlotCells *s, uint32_t allocations);
VPRIV void record_slot_access(RecordSlotCells *s, uint32_t id, int64_t off,
                              uint32_t size);
/* Single-pass alternative: collects exact details when an allocation first
 * becomes multi-range, so callers do not replay their complete record stream.
 * Use collect for every access, without a separate detail phase. Never mix
 * modes after an allocation has become multi-range; access alone retains no
 * exact history for subsequent streaming collection. */
VPRIV void record_slot_collect(RecordSlotCells *s, uint32_t id, int64_t off,
                               uint32_t size);
VPRIV void record_slot_escape(RecordSlotCells *s, uint32_t id);
VPRIV void record_slot_detail(RecordSlotCells *s, uint32_t id, int64_t off,
                              uint32_t size);
VPRIV bool record_slot_finish(RecordSlotCells *s);
VPRIV uint32_t record_slot_find(const RecordSlotCells *s, uint32_t id,
                                int64_t off, uint32_t size);
/* Value identity is target-owned: a native register with a write version.
 * No physical register numbering or SSA is assumed here.
 * The caller supplies nonzero block generations and advances value versions
 * for every definition, including partial/implicit writes and opaque records.
 */
inline constexpr uint32_t RECORD_SLOT_NO_VALUE = UINT32_MAX;
inline constexpr uint32_t RECORD_SLOT_NO_STORE = UINT32_MAX;
struct RecordSlotValue {
    uint32_t generation, version, memory, position, last, value, loads;
};
struct RecordSlotValues {
    common::vector<RecordSlotValue> values;
};
VPRIV bool record_slot_values_begin(RecordSlotValues *s, uint32_t cells);
/* Only classified good cells may be queried. A load clears the pending store
 * even when forwarding fails. Load counts survive block generation changes.
 */
VPRIV RecordSlotValue *record_slot_value_get(RecordSlotValues *s, uint32_t cell,
                                             uint32_t gen, bool load);
VPRIV bool record_slot_value_is_available(const RecordSlotValue *a,
                                          uint32_t version, uint32_t memory,
                                          bool escaped);
/* Record an unforwarded load or a store after the target's value definitions.
 * Return the overwritten, unread store's position, or RECORD_SLOT_NO_STORE.
 * After a forwarded load the adapter only extends a->pos as needed for its
 * existing liveness; it must not count the removed memory read as a load.
 */
VPRIV uint32_t record_slot_value_note(RecordSlotValue *a, bool load,
                                      bool escaped, uint32_t value,
                                      uint32_t version, uint32_t memory,
                                      uint32_t pos);
VPRIV bool record_slot_value_is_dead(const RecordSlotValues *s, uint32_t cell,
                                     bool escaped);
} // namespace codegen
#endif
