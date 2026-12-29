/* new char[n]() clears its memory once: the loop that the front end builds for it, whose stores became a
 * memset, does not stay to step a pointer over each byte.
 *
 * Why: V8's TypedElementsAccessor<...>::CopyElementsFromTypedArray clears such a buffer.  A loop of the front end's own is
 * not marked as one that ends, and delete-loops knew the step of a number, not that of a pointer.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * COUNT: zeroed: \tcallq\tmemset: 1
 * NO-MATCH: zeroed: \taddq\t\$1,
 * COUNT: zeroed: \tcmp: 1
 */
extern "C" char *zeroed(unsigned long n)
{
    return new char[n]();
}
