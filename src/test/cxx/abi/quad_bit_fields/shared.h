/* [abi:calls] across compilers: classes of a long double and bit-fields,
   which share bytes, by value */
#ifndef SHARED_H
#define SHARED_H

struct __attribute__((packed)) Tail {
    long double l;
    unsigned k : 12, j : 13, i : 7;
};
struct Head {
    unsigned k : 12, j : 11, i : 9;
    long double l;
};

Tail tail_next(Tail t);
Head head_next(Head h);

#endif
