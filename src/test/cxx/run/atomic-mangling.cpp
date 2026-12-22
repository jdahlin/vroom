// std: c++20
/* cxx-run-flags: -fsema2 */
/* [abi:mangling-qualified]: _Atomic(T) is the vendor qualified type
   U7_Atomic, clang's, wherever a type is written in a name; the object's
   symbols are compared with clang's (atomic-mangling.symbols) */
struct S {
    int a;
};
template <class T> struct W {
};
template <class T> void deduced(_Atomic(T) *) {}
template void deduced<int>(_Atomic(int) *);
void pointer(_Atomic(int) *) {}
void reference(_Atomic(int) &) {}
void constant(const _Atomic(long) &&) {}
void to_atomic_pointer(_Atomic(int *) const *) {}
void array(_Atomic(int) (&)[4]) {}
void argument(W<_Atomic(char)>) {}
void function(void (*)(_Atomic(short))) {}
void class_(_Atomic(S) *) {}
void twice(_Atomic(S) *, _Atomic(S) *, _Atomic(int) *, _Atomic(int) *) {}
struct X {
    void member(_Atomic(unsigned) *);
};
void X::member(_Atomic(unsigned) *) {}
_Atomic(int) returned()
{
    return 1;
}
int main()
{
    _Atomic(int) one = returned();
    return one - 1;
}
