#pragma once
template <class T> T larger(T a, T b) { return a < b ? b : a; }
inline int limit() { static int calls = 0; return ++calls; }
