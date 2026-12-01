// [temp.arg.nontype]/2, [temp.deduct]/8: a non-matching pointer-to-member
// template argument is ill-formed, enabling SFINAE across overloads.

struct Base {
    int f2(int a, int b) { return a + b; }
    int f3(int a, int b, int c) { return a + b + c; }
};

struct Helper {
    Base *b;
    template <int (Base::*fn)(int, int, int)> int call(int a, int c) {
        return (b->*fn)(a, a, c);
    }
    template <int (Base::*fn)(int, int)> int call(int a, int c) {
        return (b->*fn)(a, c);
    }
};

int main() {
    Base b;
    Helper h{&b};
    if (h.call<&Base::f2>(3, 4) != 7)
        return 1;
    if (h.call<&Base::f3>(3, 4) != 10)
        return 2;
    return 0;
}
