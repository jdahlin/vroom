/* Each operand of a condition's && is branched on also where one has an increment or an assignment in it, as
 * clang (and vcc's C front end): the inner && is no value that is tested again.
 *
 * Why: zlib's longest_match compares `*++scan == *++match` eight times and then scan < strend.  As C++ it ran
 * 46 % more instructions than as C.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * COUNT: before: \tj[a-z]+\t: 4..5
 * NO-MATCH: before: xorl[\s\S]*testl
 * COUNT: after: \tj[a-z]+\t: 4..5
 * NO-MATCH: after: xorl[\s\S]*testl
 * COUNT: assigned: \tj[a-z]+\t: 4..5
 * NO-MATCH: assigned: xorl[\s\S]*testl
 */
typedef const unsigned char *Bytes;
extern "C" Bytes before(Bytes s, Bytes m, Bytes end)
{
    do {
    } while (*++s == *++m && *++s == *++m && *++s == *++m && s < end);
    return s;
}
extern "C" Bytes after(Bytes s, Bytes m, Bytes end)
{
    do {
    } while (*s++ == *m++ && *s++ == *m++ && *s++ == *m++ && s < end);
    return s;
}
extern "C" Bytes assigned(Bytes s, Bytes m, Bytes end)
{
    do {
    } while (*(s += 1) == *(m += 1) && *(s += 2) == *(m += 2) &&
             *(s += 1) == *(m += 1) && s < end);
    return s;
}
