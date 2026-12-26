#pragma once
#warning from the shared header
namespace n
{
struct S {
    int v;
};
struct T : S {
};
inline int f(S s) { return s.v; }
} // namespace n
template <class T> int call(T t) { return f(t); }
inline int use() { return call(n::T{}); }
