#ifndef WITHIN_PLAIN_H
#define WITHIN_PLAIN_H
struct Plain {
    char kind;
    long value;
};
int plain(int);
inline int twice(int n)
{
    return plain(n) + plain(n + 1);
}
#endif
