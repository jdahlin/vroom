/* [temp.spec.partial.member]: members of a constrained partial
   specialization defined outside it (V8's ExternalPointerMember) */
template <int N> concept Small = (N < 4);
template <int N> struct M {
    int get() const;
};
template <int N>
    requires Small<N>
struct M<N> {
    int get() const;
    int other() const;
};
template <int N> int M<N>::get() const { return N + 100; }
template <int N>
    requires Small<N>
int M<N>::get() const { return N; }
template <int N>
    requires Small<N>
int M<N>::other() const { return N + 1; }
int main() { M<2> a; M<9> b; return a.get() != 2 || a.other() != 3 || b.get() != 109; }
