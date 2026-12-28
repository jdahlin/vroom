/* diag-vxx-flags: -ferror-limit=0 -std=c++20  */
/* [temp.variadic]/7: "An appearance of a name of a pack that is not
   expanded is ill-formed", of each construct that holds one; in a
   lambda-expression, a pack declared outside it is the business of the
   expression it is part of */
void swallow(...);
template<class...T> struct Tup{}; template<class T> struct One{ int x; };
template<class...T> void e1(T...t) { swallow(t); }
template<class...T> void e2(T...t) { int x = t; }
template<class...T> void e3(T...t) { T x; }
template<class...T> void e4(T...t) { if (t) {} }
template<class...T> void e5(T...t) { return t; }
template<class...T> void e6(T t) { }
template<class...T> T e7();
template<class...T> struct s1 { T x; };
template<class...T> struct s2 { int x : sizeof(T); };
template<class...T> struct s3 { static_assert(sizeof(T)); };
template<class...T> struct s4 { enum { a = sizeof(T) }; };
template<class...T> struct s5 { enum E : T { a }; };
template<class...T> struct s6 : T { };
template<class...T> struct s7 { using T::x; };
template<class...T> struct s8 { friend T; };
template<class...T> struct s9 { int a = sizeof(T); };
template<class...T> struct t1 { void f(int a = sizeof(T)); };
template<class...T> struct t2 { template<T t> struct U; };
template<class...T> struct t3 { void f() throw(T); };
template<class...T> struct t4 { using U = One<T>; };
template<class...T> struct t5 { typedef One<T> U; };
template<class...T> void f1(T...t) { try {} catch (T) {} }
template<class...T> void f2(T...t) { for (int i : t) {} }
template<class...T> void f3(T...t) { while (t) {} }
template<class...T> void f4(T...t) { switch (t) {} }
template<class...T> void f5(T...t) { [] { T x; }; }
template<class...T> void f6(T...t) { [](T x) { }; }
template<class...T> void f7(T...t) { [t] { }; }
template<class...T> void f8(T...t) { [&] { swallow(t); }; }
template<class...T> void f9(T...t) { swallow([&] { swallow(t); }...); }
template<class...T> void g1(T...t) { swallow([&] { swallow(t); }); }
template<class...T> void g2(T...t) { ([&] { return t; }(), ...); }
template<class...T> void g3(T...t) { static int a[sizeof(T)]; }
template<class...T> void g4(T...t) { for (t; ;) {} for(;t;) {} for (;;t) {} do {} while (t); }
template<class...T> void g5(T...t) { alignas(T) int x; }
template<class...T> void g6(T...t) { throw t; }
template<class...T> requires (sizeof(T) > 1) void g7();
template<class...T> void g8() requires (sizeof(T) > 1);
template<class...T> auto g9() -> T;
template<class...T> void h1() { extern void q(T); }
template<class...T> void h2() noexcept(sizeof(T)>1);
template<class...T> void h3() { struct Q : T {}; }
template<class...T> void h4() { struct Q { T m; }; }
template<class...T> void h5() { using Q = T; }
template<class...T> void h6() { requires { T(); }; }
template<class...T> void h7() { auto x = sizeof(T); auto y{T()}; int z(T{}); }
template<class...T> struct h8 { h8() : a(T()) {} int a; };
template<class...T> struct h9 { explicit(sizeof(T)) h9(int); };
template<class T, class...U> struct i1; template<class...T> struct i1<T> {};
template<class...T> int v = sizeof(T);
template<class...T> T v2;
template<class...T> concept C = sizeof(T) > 1;
template<class...T> void i2(One<T> x);
template<class...T> void i3() { swallow([](T...x) { swallow(x); }); }
template<class...T, class...U> void g4(T...t, U...u) { t + u; }
void sw(...);
template<class...T> void a(T...t) { sw([&](auto...x) { sw(x); }...); }
template<class...T> void b(T...t) { sw([&](auto...x) { sw(t); sw(x...); }...); }
template<class...T> void c(T...t) { sw([&] { struct L { T m; void f(T); }; static_assert(sizeof(T)); using Q = T; return 1; }()...); }
void cc() { c(1, 2L); }
template<class...T> void d(T...t) { sw([&] { return [=] { return t; }(); }()...); }
void dd() { d(1, 2L); }
template<class...T> void e(T...t) { sw([&] { return [=] { return t; }(); }()); }
template<class...T> void h(T...t) { sw([...x = t] { return x; }); }
template<class...T> void i(T...t) { sw([x = t] { return x; }...); }
template<class...T> void j(T...t) { sw([&] { return ({ t; }); }...); }
