#ifndef DEFINED_PLAIN_H
#define DEFINED_PLAIN_H
struct Plain {
    int value;
    int twice() const { return 2 * value; }
};
#endif
