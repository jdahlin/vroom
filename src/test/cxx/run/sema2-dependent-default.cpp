/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.param]/12: a default template-argument after a dependent one, of
   a type, of a type naming an earlier one, and of a value */
template<class T> struct Id { typedef T type; };
template<class T, class U = T, class V = Id<U>, int N = 3> struct P {
    typename V::type v;
    int f() { return int(v) + N; }
};
template<class T> struct H { P<T> p; P<T, long> q; };
int main() {
    H<char> h;
    h.p.v = 1;
    h.q.v = 2;
    return h.p.f() == 4 && h.q.f() == 5 && sizeof h.p.v == 1 &&
                   sizeof h.q.v == sizeof(long)
               ? 0 : 1;
}
