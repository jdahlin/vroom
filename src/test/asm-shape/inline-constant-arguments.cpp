/* The inliner weighs a callee as the call's constants leave it: `copy(..., Plain)` is one loop's worth of code, all
 * of `copy` is too much to inline.
 *
 * Why: V8's Factory::InitializeJSObjectFromMap and the like take a mode that nearly every caller writes as a constant;
 * clang inlines them there.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -std=c++20
 * COUNT: _Z5plainPiPKi: call|jmp: 0
 * COUNT: _Z7unknownPiPKi4Mode: call|jmp.*copy: 1
 */
enum Mode { Plain, Checked, Logged };
void log(int, int, int);
void check(const int *, int);
void copy(int *to, const int *from, Mode mode)
{
    switch (mode) {
    case Plain:
        to[0] = from[1];
        break;
    case Checked:
        check(from, 1);
        check(from + 1, 2);
        check(from + 2, 3);
        to[0] = from[0] * from[1] + from[2] * from[3];
        to[1] = from[4] * from[5] + from[6] * from[7];
        check(to, 4);
        break;
    case Logged:
        log(1, from[0], from[1]);
        log(2, from[2], from[3]);
        log(3, from[4], from[5]);
        to[0] = from[1] ^ from[2];
        log(4, to[0], to[1]);
        break;
    }
}
void plain(int *to, const int *from) { copy(to, from, Plain); }
void unknown(int *to, const int *from, Mode mode) { copy(to, from, mode); }
