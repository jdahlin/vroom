#ifndef NAMES_H
#define NAMES_H
namespace N {
template <class T> struct Box { T held; T get() const { return held; } };
typedef Box<char> Letter;
using Number = Box<int>;
struct Plain { int x; };
enum Loose { loose_one = 1 };
enum class Strict { one = 1 };
inline int seven() { return 7; }
inline constexpr int three = 3;
template <class T> T same(T t) { return t; }
template <class T> concept Small = sizeof(T) <= 4;
inline int width(int) { return 1; }
inline int width(long) { return 2; }
inline int not_exported() { return 100; }
inline int operator+(Plain a, Plain b) { return a.x + b.x; }
}
#endif
