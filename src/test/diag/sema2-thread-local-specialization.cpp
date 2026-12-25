template <class T> int f(T);
template thread_local int f<int>(int);
template <class T> struct S { static thread_local T m; static T n; };
template <> int S<int>::m = 1;
template <> thread_local int S<int>::n = 1;
