// [temp.deduct.call]/4 (CWG1391): a parameter that depends on no template
// parameter takes part in deduction by its conversion; elems(v, v + 2) must
// not pick the (const T *, size_t) template, whose size_t does not take a
// pointer (gmock's ElementsAreArray overloads).
typedef unsigned long size_t;

template <class T> struct matcher {
    const T *a, *b;
    size_t size() const { return b - a; }
};

template <class Iter> matcher<int> elems(Iter first, Iter last) {
    return {first, last};
}

template <class T>
auto elems(const T *p, size_t n) -> decltype(elems(p, p + n)) {
    return elems(p, p + n);
}

int main() {
    int v[3] = {1, 2, 3};
    if (elems(v, 3).size() != 3)
        return 1;
    if (elems(v, v + 2).size() != 2)
        return 2;
    return 0;
}
