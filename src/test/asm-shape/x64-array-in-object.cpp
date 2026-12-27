/* A loop over an array of records inside an object: base, offset and the fields' places are one
 * operand each, and one counter counts the bytes.  Skia's rectangle benchmark made the array's
 * address each round and counted twice (vir/pass/row-offsets.cpp, induction-offsets.cpp).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * TEXT: sum: 40\(%r\w+,%r\w+,1\)
 * TEXT: sum: 48\(%r\w+,%r\w+,1\)
 * NO-TEXT: sum: leaq\t40\(
 * TEXT: sum: cmpq\t\$32768
 * NO-TEXT: sum: cmpq\t\$2048
 */
struct Record {
    double left;
    double right;
};
struct Object {
    long long header[5];
    Record records[2048];
};
extern "C" double sum(const Object *o, double limit)
{
    double s = 0;
    for (unsigned long long i = 0; i < 2048; i++) {
        const Record &r = o->records[i];
        if (r.left < limit)
            s += r.right / (r.left + limit);
    }
    return s;
}
