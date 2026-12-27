// sorted-table: a loop that walks a sorted constant table to the first element
// that ends it is a binary search without branches in front of the loop:
// ceil(log2 20) + 1 = 6 loads and selects, then the loop entered where it
// ends, its latch a trap.  A table that is not sorted, or not constant, keeps
// its loop.
// ROW: sorted-table
// AFTER: sorted-table
// COUNT: bucket: i64 = select : 6
// COUNT: bucket: trap : 1
// COUNT: bucket_unsorted: i64 = select : 0
// COUNT: bucket_writable: i64 = select : 0
static const unsigned short limits[20] = {3,   7,   12,  20,   33,   54,   88,
                                          143, 232, 376, 609,  986,  1596, 2583,
                                          4180, 6764, 10945, 30000, 60000, 65535};
static const unsigned short unsorted[20] = {3,   7,   12,  20,   33,   54,   88,
                                            143, 232, 376, 9,    986,  1596, 2583,
                                            4180, 6764, 10945, 30000, 60000, 65535};
unsigned short writable[20] = {3,   7,   12,  20,   33,   54,   88,
                               143, 232, 376, 609,  986,  1596, 2583,
                               4180, 6764, 10945, 30000, 60000, 65535};

unsigned bucket(unsigned v)
{
    unsigned i;

    for (i = 0; i < 20; i++)
        if (v <= limits[i])
            break;
    return i;
}

unsigned bucket_unsorted(unsigned v)
{
    unsigned i;

    for (i = 0; i < 20; i++)
        if (v <= unsorted[i])
            break;
    return i;
}

unsigned bucket_writable(unsigned v)
{
    unsigned i;

    for (i = 0; i < 20; i++)
        if (v <= writable[i])
            break;
    return i;
}
