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
// COUNT: find_pointer: i32x4 = load : 2
// COUNT: find_pointer: i64 = psub : 1
// COUNT: find_sentinel: i32x4 = load : 2
// COUNT: find_int_index: i32x4 = load : 2
// COUNT: find_short: i16x8 = load : 2
// COUNT: find_short: i16x8 = vicmp.eq : 2
// COUNT: find_byte: i32x4 = load : 2
// COUNT: find_byte: i32x4 = vicmp.eq : 1
// COUNT: find_rounds: i32x4 = load : 4
// COUNT: find_rounds: i64 = select : 2
// COUNT: find_rounds_of_three: i32x4 = load : 0
// COUNT: find_greater: i32x4 = vicmp.sgt : 2
// COUNT: find_short_greater: i16x8 = load : 0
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

const int *find_pointer(const int *p, const int *end, int key)
{
    for (; p != end; ++p)
        if (*p == key)
            break;
    return p;
}

const int *find_sentinel(const int *p, int key)
{
    while (*p != key)
        p++;
    return p;
}

int find_int_index(const int *a, int n, int key)
{
    for (int i = 0; i < n; i++)
        if (a[i] == key)
            return i;
    return -1;
}

/* (an int key: arm64 extends a short one inside the loop, which the pass does not take) */
long find_short(const short *a, long n, int key)
{
    long i;

    for (i = 0; i < n; i++)
        if (a[i] == key)
            break;
    return i;
}

long find_greater(const int *a, long n, int key)
{
    long i;

    for (i = 0; i < n; i++)
        if (a[i] > key)
            break;
    return i;
}

long find_short_greater(const short *a, long n, short key)
{
    long i;

    for (i = 0; i < n; i++)
        if (a[i] > key)
            break;
    return i;
}

/* (an int key, as find_short's) */
long find_byte(const unsigned char *a, long n, int key)
{
    long i;

    for (i = 0; i < n; i++)
        if (a[i] == key)
            break;
    return i;
}

/* four elements a round and a count of rounds, then the rest (libstdc++'s std::find): the
   rounds read two vectors a chunk, and so does the loop of the rest */
const int *find_rounds(const int *first, const int *last, int key)
{
    long trips = (last - first) >> 2;

    for (; trips > 0; --trips) {
        if (first[0] == key)
            return first;
        if (first[1] == key)
            return first + 1;
        if (first[2] == key)
            return first + 2;
        if (first[3] == key)
            return first + 3;
        first += 4;
    }
    for (; first != last; ++first)
        if (*first == key)
            return first;
    return last;
}

/* a round of 12 bytes: chunks of 32 do not end where rounds do */
const int *find_rounds_of_three(const int *first, long trips, int key)
{
    for (; trips > 0; --trips) {
        if (first[0] == key)
            return first;
        if (first[1] == key)
            return first + 1;
        if (first[2] == key)
            return first + 2;
        first += 3;
    }
    return first;
}
