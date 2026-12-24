/* A switch that only chooses constants has no jump table: a range check and a field of a constant.
 *
 * Why: SkPath's iterator asks each verb for its number of points; the indirect jump and a block
 * for each case made pathiter_priv 3.5 times clang's instructions.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-MATCH: points: jmpq?	\*
 * WITH: points: shrl
 * NO-MATCH: back: jmpq?	\*
 * WITHOUT: back: shrl
 * NO-MATCH: vowel: jmpq?	\*
 * WITH: vowel: shrl
 */
enum class Verb { Move, Line, Quad, Conic, Cubic, Close };
extern "C" {
int points(Verb v)
{
    switch (v) {
    case Verb::Move: return 1;
    case Verb::Line: return 1;
    case Verb::Quad: return 2;
    case Verb::Conic: return 2;
    case Verb::Cubic: return 3;
    case Verb::Close: return 0;
    }
    return 0;
}
int back(Verb v)
{
    switch (v) {
    case Verb::Move: return 0;
    case Verb::Line: return -1;
    case Verb::Quad: return -1;
    case Verb::Conic: return -1;
    case Verb::Cubic: return -1;
    case Verb::Close: return -1;
    }
    return 7;
}
bool vowel(int c)
{
    switch (c) {
    case 'a':
    case 'e':
    case 'i':
    case 'o':
    case 'u':
        return true;
    default:
        return false;
    }
}
}
