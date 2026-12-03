// [temp.deduct.conv]/1: a conversion function template returning a class
// specialization (gmock's operator Matcher<Container>()) deduces no pointer:
// the class does not convert to int *, and is_constructible says so.
template <class C> struct Matcher {
    C *p;
};

template <class T> struct EM {
    template <class C> operator Matcher<C>() const { return Matcher<C>{nullptr}; }
};

static_assert(!__is_convertible(EM<int>, int *), "");
static_assert(!__is_constructible(int *, EM<int>), "");
static_assert(__is_convertible(EM<int>, Matcher<long>), "");

int main() {
    Matcher<long> m = EM<int>();
    return m.p != nullptr;
}
