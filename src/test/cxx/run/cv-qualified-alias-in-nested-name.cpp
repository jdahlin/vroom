// [basic.lookup.qual]/1, [temp.alias]/2: a cv-qualified alias template
// specialization in a nested-name-specifier ignores top-level cv-qualifiers.

template <class T> struct remove_ref {
    using type = T;
};
template <class T> struct remove_ref<T &> {
    using type = T;
};
template <class T> using remove_ref_t = typename remove_ref<T>::type;

struct Pair {
    using first_type = int;
};

template <class P> typename remove_ref_t<P>::first_type get(P &&) {
    return 42;
}

int main() {
    const Pair p{};
    if (get(p) != 42)
        return 1;
    return 0;
}
