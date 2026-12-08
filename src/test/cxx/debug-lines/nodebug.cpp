// bench/cxx-debug-lines.py: an inlined nodebug function (clang's attribute,
// as <immintrin.h>'s intrinsics have it) has no rows of its own: its code is
// at the line that calls it, as clang's
static inline __attribute__((__always_inline__, __nodebug__)) int twice(int x)
{
    int y = x * 2; // norow
    return y + 1; // norow
}

int f(int x)
{
    int a = twice(x); // row
    return twice(a); // row
}
