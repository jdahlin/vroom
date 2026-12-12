// These names need productions the Microsoft mangler does not yet implement.
struct Record;
void pointer(Record **);
void variadic(Record, ...);
void record(Record);

// MSVC-UNSUPPORTED: 3
