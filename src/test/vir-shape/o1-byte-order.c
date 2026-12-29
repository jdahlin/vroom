// Shifts, masks and ors that put a value's bytes in the opposite order are one bswap: clang finds
// them, and C has no other way to write it (Misc/revertBits).
// ROW: byte-order
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: byte-order
// COUNT: word: v\d+:i32 = bswap v\d+: 1
// COUNT: word: v\d+:i32 = or .*: 0
// COUNT: twice: v\d+:i32 = bswap v\d+: 1
unsigned word(unsigned n)
{
    return ((n & 0xff000000u) >> 24) | ((n & 0x00ff0000u) >> 8) |
           ((n & 0x0000ff00u) << 8) | ((n & 0x000000ffu) << 24);
}
/* the swapped value itself is an or that several masks read */
unsigned twice(unsigned n)
{
    n = ((n >> 4) & 0x0f0f0f0fu) | ((n & 0x0f0f0f0fu) << 4);
    return n >> 24 | (n >> 8 & 0xff00u) | (n << 8 & 0xff0000u) | n << 24;
}
