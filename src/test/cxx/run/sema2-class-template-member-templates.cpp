/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.mem]/1 member function templates of a class template:
   declared in each specialization with the class's arguments
   ([temp.inst]/3), called with explicit and deduced arguments, one with a
   default template-argument naming the class's parameter; each body
   instantiated with both argument lists.  The exit status is the number
   of wrong values */
template <class T> struct Box {
    T value;
    template <class U> U as() const { return U(value); }
    template <class U> void add(U x) { value = value + T(x); }
    template <class U = T> U doubled() const { return U(value + value); }
};
int main() {
    int wrong = 0;
    Box<int> b;
    b.value = 3;
    wrong += b.as<long>() != 3;
    b.add(2.0);
    wrong += b.value != 5;
    wrong += b.doubled() != 10;
    Box<double> d;
    d.value = 1.5;
    d.add(1);
    wrong += d.as<int>() != 2;
    return wrong;
}
