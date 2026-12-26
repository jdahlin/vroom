#pragma once
namespace n
{
struct Base {
};
struct S : Base {
};
inline int f(Base) { return 1; }
} // namespace n
template <class T> int call(T t) { return f(t); }
inline int use() { return call(n::S{}); }
