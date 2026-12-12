// [impl.clang] only the declaration of an operator new with a dependent
// first parameter is an error: a call of ::operator new(T) in a member's
// body, where T is a base class's constant, is not.
struct B {
    static constexpr __SIZE_TYPE__ T = 8;
};
template <class T> struct A : B {
    void *f() { return ::operator new(T); }
};
int main() { return 0; }
