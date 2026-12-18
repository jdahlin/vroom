template<class... Ts> struct S {
    template<Ts... Vs, class U> static int f() { return sizeof...(Vs); }
};
static_assert(__is_same(decltype(&S<int, char>::f<1, 2, int>), int (*)()));
int main() { return 0; }
