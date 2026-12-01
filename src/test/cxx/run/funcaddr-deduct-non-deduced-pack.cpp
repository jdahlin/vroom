// [temp.deduct.type]/2, /5: taking the address of an overloaded function
// template with a non-deduced trailing parameter pack fails deduction cleanly
// for overloads with undeduced non-pack parameters.

template <class T> struct Id {
    using type = T;
};

int called = 0;

template <class Obj, class R, class... Args>
R invoke(void *, typename Id<Args>::type... args) {
    called = 7;
}

template <class Obj, class Fun, Fun F, class R, class... Args>
R invoke(void *, typename Id<Args>::type... args) {
    called = 99;
}

template <class R, class... Args> struct Ref {
    R (*fn)(void *, typename Id<Args>::type... args);
    Ref() : fn(&invoke<int, R, Args...>) {}
};

int main() {
    Ref<void, int> r;
    r.fn(nullptr, 1);
    if (called != 7)
        return 1;
    return 0;
}
