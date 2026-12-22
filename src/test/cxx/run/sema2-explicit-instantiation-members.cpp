/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.explicit]/4, /11: a member class, a constructor, a destructor and a
   conversion function of a class template's specialization explicitly
   instantiated */
static int made;
template <class T> struct A {
    T kept = 0;
    A() { made++; }
    A(int n) : kept(n) {}
    template <class U> A(U *p) : kept(*p) {}
    ~A() { made++; }
    operator T() const { return kept; }
    struct N {
        int g() { return 2; }
        static inline int t = 3;
    };
};
template struct A<int>::N;
template A<int>::A();
template A<int>::A(int);
template A<int>::A(char *);
template A<int>::~A();
template A<int>::operator int() const;

int main()
{
    char c = 5;
    int total = 0;
    {
        A<int> a, b(4), d(&c);
        total = a + b + d;
    }
    A<int>::N n;
    return total != 9 || made != 4 || n.g() + A<int>::N::t != 5;
}
