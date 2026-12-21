/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.mem]/1 member function templates of a class: called with
   deduced arguments, with explicit ones (a member access whose
   id-expression is a template-id, [temp.names]), a non-type parameter,
   and from another member function.  The exit status is the number of
   wrong values */
struct Counter {
    int n = 0;
    template <class T> void add(T x) { n += static_cast<int>(x); }
    template <class T> T get() const { return T(n); }
    template <int K> int scaled() const { return K * n; }
    void twice() { add(n); }
};
int main() {
    int wrong = 0;
    Counter c;
    c.add(3);
    c.add(2.5);
    wrong += c.n != 5;
    wrong += c.get<long>() != 5;
    wrong += c.scaled<3>() != 15;
    c.twice();
    wrong += c.n != 10;
    return wrong;
}
