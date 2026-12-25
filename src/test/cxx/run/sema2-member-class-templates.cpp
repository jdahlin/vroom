/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.mem]/1 member class templates: of a class (named by a
   qualified template-id, [dcl.type.simple]/1), and of a class template,
   whose specializations take the enclosing specialization's arguments
   too ([temp.inst]/3), named from outside and made by a member function
   template whose body assigns to a dependent member.  The exit status is
   the number of wrong values */
struct S {
    template <class T> struct Pair {
        T first, second;
        T sum() const { return first + second; }
    };
};
template <class T> struct Outer {
    T base;
    template <class U> struct Inner {
        T t;
        U u;
        long total() const { return t + u; }
    };
    template <class U> Inner<U> make(U u) const {
        Inner<U> made;
        made.t = base;
        made.u = u;
        return made;
    }
};
int main() {
    int wrong = 0;
    S::Pair<int> p;
    p.first = 2;
    p.second = 3;
    wrong += p.sum() != 5;
    Outer<int>::Inner<char> i;
    i.t = 4;
    i.u = 1;
    wrong += i.total() != 5;
    Outer<short> o;
    o.base = 7;
    wrong += o.make(3L).total() != 10;
    return wrong;
}
