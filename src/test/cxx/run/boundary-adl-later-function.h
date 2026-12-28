#pragma once
namespace n
{
struct S {
};
} // namespace n
template <class T> int call(T t) { return f(t); }
inline int use() { return call(n::S{}); }
