// search-loops: a loop that looks for the first element equal to a key reads
// two aligned vectors a round, compares each with the key in every lane and
// leaves to the loop as it was when a lane is equal or fewer than eight
// elements are left.
// (vtest suite vir-equiv runs the function before and after the pass: this is
// the source that has the pass change something.)
// ROW: search-loops
// AFTER: search-loops
// COUNT: find: i32x4 = load : 2
// COUNT: find: i32x4 = vicmp.eq : 2
// COUNT: find: i32 = vreduce : 1
// COUNT: find_step_two: i32x4 = load : 0
// COUNT: find_and_store: i32x4 = load : 0
long find(const int *a, long n, int key)
{
    long i;

    for (i = 0; i < n; i++)
        if (a[i] == key)
            break;
    return i;
}

long find_step_two(const int *a, long n, int key)
{
    long i;

    for (i = 0; i < n; i += 2)
        if (a[i] == key)
            break;
    return i;
}

long find_and_store(int *a, long n, int key)
{
    long i;

    for (i = 0; i < n; i++) {
        if (a[i] == key)
            break;
        a[i] = 0;
    }
    return i;
}
