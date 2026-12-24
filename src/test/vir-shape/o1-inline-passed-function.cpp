// A function passed as an argument is inlined where the function it is passed to has been: its
// parameter there is a variable written once (vir/inline.cpp, called_variables_resolve).  Skia's
// A8 blitter gives a row its blend function that way; each pixel was a call.
// ROW: none
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: redundant-extensions
//
// change: directly, and through a second function
// CHECK-NOT: _Z6directPhi: call
// CHECK-NOT: _Z5twicePhi: call
//
// keep, never: a variable written twice, one whose address is taken, a volatile one, and a parameter
// COUNT: _Z7writtenPhii: call v: 1
// COUNT: _Z5takenPhi: call v: 1
// COUNT: _Z4heldPhi: call v: 1
// COUNT: _Z5givenPhPFhhhE: call v: 1
//
// keep, todo: a function kept in a member of the lambda; a lambda converted to a pointer, which the
// conversion's copy hands over as a block's parameter
// COUNT: _Z5localPhi: call: 1
// COUNT: _Z8capturedPhi: call: 1
typedef unsigned char Byte;
static Byte over(Byte s, Byte d)
{
    return s + d * 3;
}
static Byte under(Byte s, Byte d)
{
    return d + s * 5;
}
void other(Byte (**)(Byte, Byte));

template <typename M>
__attribute__((always_inline)) inline void row(Byte *d, int n, M blend)
{
    for (int i = 0; i < n; i++)
        d[i] = blend(d[i], 7);
}
template <typename M>
__attribute__((always_inline)) inline void rows(Byte *d, int n, M blend)
{
    row(d, n, blend);
}
void direct(Byte *d, int n)
{
    row(d, n, over);
}
void twice(Byte *d, int n)
{
    rows(d, n, over);
}
void local(Byte *d, int n)
{
    Byte (*blend)(Byte, Byte) = [](Byte s, Byte e) -> Byte { return s ^ e; };
    row(d, n, blend);
}
void written(Byte *d, int n, int which)
{
    Byte (*blend)(Byte, Byte) = over;
    if (which)
        blend = under;
    row(d, n, blend);
}
void taken(Byte *d, int n)
{
    Byte (*blend)(Byte, Byte) = over;
    other(&blend);
    d[n] = blend(d[0], 1);
}
void held(Byte *d, int n)
{
    Byte (*volatile blend)(Byte, Byte) = over;
    d[n] = blend(d[0], 1);
}
void given(Byte *d, Byte (*blend)(Byte, Byte))
{
    d[0] = blend(d[0], 1);
}
void captured(Byte *d, int n)
{
    Byte (*blend)(Byte, Byte) = over;
    auto f = [blend](Byte x) { return blend(x, 9); };
    d[n] = f(d[0]);
}
