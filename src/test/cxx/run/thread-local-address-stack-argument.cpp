// The address of a function-local thread_local is the fifth argument of a call, so it goes to a stack
// slot.  On Windows x64 the address comes from _tls_index and the TEB's block array through r11, and
// the allocator may pick r11 for the result: the sequence must not use r11 for the index as well.
struct Work {
    int cells[64];
    unsigned n, m;
};

struct Finder {
    const int *first;
    const int *last;
    unsigned stamp;
};

[[gnu::noinline]] static void collect(Finder &finder, bool wide, unsigned pre, unsigned count, Work *work)
{
    work->n = pre + count + finder.stamp + (finder.last - finder.first);
    work->m = wide;
    work->cells[3] = 7;
}

[[gnu::noinline]] static unsigned use(const int *first, const int *last, bool wide, unsigned pre, unsigned count)
{
    static thread_local Work work;
    Finder finder = {first, last, 1};

    work.n = work.m = 0;
    collect(finder, wide, pre, count, &work);
    return work.n * 10 + work.m + work.cells[3];
}

int main()
{
    int data[4] = {1, 2, 3, 4};

    // n = 2 + 3 + 1 + 4 = 10, m = 1, cell = 7
    if (use(data, data + 4, true, 2, 3) != 108)
        return 1;
    return 0;
}
