/* diag-vxx-flags: -std=c++20 */
/* sema2, [class.virtual]/4, /5: `override` and `final` of a class template's
   member function are judged in each specialization */
struct Base {
    virtual int put(int) { return 1; }
};
template <class T> struct Overrides : Base {
    int put(T) override { return 2; }
};
template <class T> struct Final : Base {
    int put(T) final { return 3; }
};
Overrides<int> valid;
Overrides<long> invalid;
Final<int> valid_final;
Final<char> invalid_final;
