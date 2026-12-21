/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.class] class templates named by template-ids
   ([temp.names]): type and non-type arguments ([temp.arg]), one
   specialization per argument list ([temp.type]), data members of the
   parameter's type, member functions instantiated when called
   ([temp.inst]/4), constructors with mem-initializers, a member calling
   another, a destructor, a member typedef, a specialization as a data
   member's type and as a function's parameter.  The symbols are clang's;
   the exit status is the number of wrong values */
int destroyed;
template <class T> struct Box {
    typedef T value_type;
    T v;
    Box(T x) : v(x) {}
    ~Box() { destroyed = destroyed + 1; }
    T get() { return v; }
    void set(T x) { v = x; }
    T twice() { return get() + get(); }
};
template <class T, int N> struct Scaled {
    T base;
    T value() { return base * N; }
    int count() { return N; }
};
struct Holder {
    Scaled<long, 2> inner;
};
int unbox(Box<int> &b)
{
    return b.get();
}
int main()
{
    int wrong = 0;
    {
        Box<int> b(4);
        wrong += b.get() != 4;
        b.set(7);
        wrong += unbox(b) != 7;
        wrong += b.twice() != 14;
        Box<long> c(10L);
        Box<long>::value_type l = c.get();
        wrong += l != 10;
        Box<int> again(1);
        wrong += again.get() != 1;
    }
    wrong += destroyed != 3;
    Scaled<int, 3> s;
    s.base = 5;
    wrong += s.value() != 15;
    wrong += s.count() != 3;
    Holder h;
    h.inner.base = 21;
    wrong += h.inner.value() != 42;
    return wrong;
}
