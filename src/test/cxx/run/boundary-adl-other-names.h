#pragma once
namespace n
{
struct S {
    int v;
};
inline int f(S s) { return s.v; }
inline bool operator==(S a, S b) { return a.v == b.v; }
} // namespace n
template <class T> int call(T t) { return f(t) + (t == t); }
template <class T> int later(T t);
inline int use() { return call(n::S{6}) + later(n::S{1}); }
