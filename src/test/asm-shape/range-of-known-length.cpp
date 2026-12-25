/* A length that a test has found to be 5 is 5 behind it, so std::equal over it is five compares.
 *
 * Why: Skia asks whether a path's verbs are those of a rectangle for every path it draws; the loop
 * counted two pointers and tested for the end each round.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * MATCH: same: 4\(%rdi\)
 * NO-MATCH: same: leaq|addq|\tje[^:]*\n\tjmp
 * MATCH: length: movl\t\$20, %esi
 * NO-MATCH: length: subq
 */
enum class Verb : unsigned char { Move, Line, Close };

extern const Verb rectangle[5];

extern "C" bool same(const Verb *first, unsigned long count)
{
    if (count != 5)
        return false;
    const Verb *other = rectangle;
    for (const Verb *at = first; at != first + count; ++at, ++other)
        if (*at != *other)
            return false;
    return true;
}

void take(const char *first, long length);

extern "C" void length(const char *first, long count)
{
    if (count == 20)
        take(first, first + count - first);
}
