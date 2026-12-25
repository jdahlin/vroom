/* An object of a few words that is copied from local to local is in registers, and so is one of two
 * doubles stored on each of two paths and read as a vector.
 *
 * Why: std::vector's push_back hands three captured pointers on by value, twice: each copy loaded
 * 16 bytes of two words just stored, a load that waits for both (88% of the time SkRTree::search
 * took).  Skia's skvx::Vec is returned as two doubles and read as a vector: the same wait, 56% of
 * mapping a rectangle.  SkPathIter::next builds a record of a pointer, a length, a float and a
 * byte and returns it by a copy of two vectors, 83% of its time.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-MATCH: captures: movups|xmm
 * NO-MATCH: next_record: movups
 * NO-MATCH: joined: movups.*rsp|movsd.*rsp
 * MATCH: joined: unpcklpd|movlhps|punpcklqdq
 */
struct Captured {
    const int *data;
    long count;
    int *sum;
};
template <class Work> static inline int hand_on(Work work)
{
    Work again = work;
    return again();
}
extern "C" int captures(const int *data, long count, int *sum)
{
    Captured c = {data, count, sum};
    return hand_on([c] { return c.data[c.count] + *c.sum; });
}

typedef float F4 __attribute__((vector_size(16)));
struct Rect {
    double low, high;
};
extern "C" F4 joined(bool k, double a, double b, F4 scale)
{
    Rect r;
    if (k) {
        r.low = a;
        r.high = b;
    } else {
        r.low = b * a;
        r.high = a;
    }
    F4 v;
    __builtin_memcpy(&v, &r, 16);
    return v * scale;
}

struct Record {
    const float *points;
    long count;
    float weight;
    unsigned char verb;
};
extern "C" Record next_record(const float *p, long n, int verb)
{
    Record r = {p, n, p[1], static_cast<unsigned char>(verb)};
    if (verb == 2)
        r = {p + 1, 1, p[0], 9};
    Record again = r;
    return again;
}
