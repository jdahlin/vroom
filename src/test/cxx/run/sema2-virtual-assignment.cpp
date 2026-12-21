/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [class.copy.assign]/12: the implicit copy assignment of a
   polymorphic class copies its subobjects, not the virtual table pointer:
   the left object's dynamic type stays (no .symbols: clang defines the
   implicit operator= out of line) */
struct Base {
    int tag = 1;
    virtual int value() const { return tag; }
};
struct Derived : Base {
    int value() const override { return tag + 10; }
};
int main()
{
    Derived derived;
    Base base;
    base.tag = 7;
    Base &ref = derived;
    ref = base;
    return (ref.value() != 17) + 2 * (base.value() != 7);
}
