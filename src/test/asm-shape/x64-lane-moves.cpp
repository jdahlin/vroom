/* A vector of another's lanes is one shuffle (vir/pass/lane-moves.cpp).
 *
 * Why: each lane was stored to the frame and the whole read back, a load no store can be
 * forwarded to: Skia's blur of radius 4 took 453 instructions a call where clang takes 71.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -std=c++20
 * MATCH: _Z2upDv8_t: pslldq\s+\$2,
 * NO-MATCH: _Z2upDv8_t: movw|\(%rsp\)
 * MATCH: _Z4downDv8_t: psrldq\s+\$10,
 * NO-MATCH: _Z4downDv8_t: movw|\(%rsp\)
 * MATCH: _Z5widenDv16_h: punpcklbw
 * NO-MATCH: _Z5widenDv16_h: movb|\(%rsp\)
 * MATCH: _Z6listedDv8_t: pslldq\s+\$2,
 * NO-MATCH: _Z6listedDv8_t: movw|\(%rsp\)
 */
typedef unsigned short Words __attribute__((vector_size(16)));
typedef unsigned char Bytes __attribute__((vector_size(16)));
Words up(Words v)
{
    return Words{0, v[0], v[1], v[2], v[3], v[4], v[5], v[6]};
}
Words down(Words v)
{
    return Words{v[5], v[6], v[7], 0, 0, 0, 0, 0};
}
Words widen(Bytes v)
{
    return Words{v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]};
}
struct List {
    alignas(16) unsigned short lanes[8];
    List(const unsigned short (&from)[8])
    {
        __builtin_memcpy(lanes, from, sizeof lanes);
    }
};
Words listed(Words v)
{
    List list({0, v[0], v[1], v[2], v[3], v[4], v[5], v[6]});
    Words made;
    __builtin_memcpy(&made, list.lanes, sizeof made);
    return made;
}
