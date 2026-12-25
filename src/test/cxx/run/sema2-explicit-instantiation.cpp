/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.explicit] explicit instantiation: of a class template
   specialization (its members defined, used or not: /12), of function
   templates by deduction from the declaration ([temp.deduct.decl]) and by
   explicit arguments, and an explicit instantiation declaration (extern,
   /10) followed by its definition.  The exit status is the number of
   wrong values */
template <class T> struct Box {
    T value;
    T get() const { return value; }
    void set(T v) { value = v; }
};
template struct Box<int>;
extern template struct Box<long>;
template <class T> T twice(T x) { return x + x; }
template int twice(int);
template long twice<long>(long);
template <class T, int N> T scaled(T x) { return x * N; }
template short scaled<short, 3>(short);
int main() {
    int wrong = 0;
    Box<long> b;
    b.set(4);
    wrong += b.get() != 4;
    wrong += twice(5) != 10;
    wrong += scaled<short, 3>(2) != 6;
    return wrong;
}
template struct Box<long>;
