#ifndef MONEY_H
#define MONEY_H
namespace money {
struct Coin { int worth; };
inline int worth(Coin c) { return c.worth; }
template <class T> T twice(T v) { return v + v; }
}
#endif
