/* cxx-run-flags: -std=c++20 */
/* [basic.scope.hiding]/2: a member class that a data member of its name
   hides, in a class template: the instantiation's own is the type the
   mem-initializer makes (Boost.Any's basic_any) */
template <unsigned long N, unsigned long A> struct Any {
    Any() : man(0), content() {}
    int man;
    union content {
        void *large_value;
        alignas(A) unsigned char small_value[N];
    } content;
};
int main()
{
    Any<32, 16> a;
    return a.content.small_value[31] || alignof(Any<32, 16>) != 16;
}
