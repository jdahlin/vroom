template <class... T> struct S { using F = T...[0]; };
S<int, char>::F x;
