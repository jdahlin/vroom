/* At -O3 a call in a loop of a loop is worth more code than another: `mix`, too large to inline, is inlined there and
 * nowhere else.
 *
 * Why: V8 is built at -O3, for which clang's limits are higher than at -O2; ours were -O2's.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O3
 * FLAGS: -std=c++20
 * COUNT: _Z4oncej: call|jmp.*mix: 1
 * COUNT: _Z4rowsPKjii: call: 0
 */
unsigned mix(unsigned x)
{
    unsigned h = 0;
    h = (h ^ (x >> 1)) * 16777619u;
    h = (h ^ (x >> 2)) * 16777621u;
    h = (h ^ (x >> 3)) * 16777623u;
    h = (h ^ (x >> 4)) * 16777625u;
    h = (h ^ (x >> 5)) * 16777627u;
    h = (h ^ (x >> 6)) * 16777629u;
    h = (h ^ (x >> 7)) * 16777631u;
    h = (h ^ (x >> 8)) * 16777633u;
    h = (h ^ (x >> 9)) * 16777635u;
    h = (h ^ (x >> 10)) * 16777637u;
    h = (h ^ (x >> 11)) * 16777639u;
    h = (h ^ (x >> 12)) * 16777641u;
    h = (h ^ (x >> 13)) * 16777643u;
    h = (h ^ (x >> 1)) * 16777645u;
    h = (h ^ (x >> 2)) * 16777647u;
    h = (h ^ (x >> 3)) * 16777649u;
    h = (h ^ (x >> 4)) * 16777651u;
    h = (h ^ (x >> 5)) * 16777653u;
    h = (h ^ (x >> 6)) * 16777655u;
    h = (h ^ (x >> 7)) * 16777657u;
    h = (h ^ (x >> 8)) * 16777659u;
    h = (h ^ (x >> 9)) * 16777661u;
    h = (h ^ (x >> 10)) * 16777663u;
    h = (h ^ (x >> 11)) * 16777665u;
    h = (h ^ (x >> 12)) * 16777667u;
    h = (h ^ (x >> 13)) * 16777669u;
    h = (h ^ (x >> 1)) * 16777671u;
    h = (h ^ (x >> 2)) * 16777673u;
    h = (h ^ (x >> 3)) * 16777675u;
    h = (h ^ (x >> 4)) * 16777677u;
    h = (h ^ (x >> 5)) * 16777679u;
    h = (h ^ (x >> 6)) * 16777681u;
    h = (h ^ (x >> 7)) * 16777683u;
    h = (h ^ (x >> 8)) * 16777685u;
    h = (h ^ (x >> 9)) * 16777687u;
    h = (h ^ (x >> 10)) * 16777689u;
    h = (h ^ (x >> 11)) * 16777691u;
    h = (h ^ (x >> 12)) * 16777693u;
    h = (h ^ (x >> 13)) * 16777695u;
    h = (h ^ (x >> 1)) * 16777697u;
    return h ^ (h >> 16);
}
unsigned once(unsigned x) { return mix(x); }
unsigned rows(const unsigned *p, int height, int width)
{
    unsigned sum = 0;
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
            sum += mix(p[y * width + x]);
    return sum;
}
