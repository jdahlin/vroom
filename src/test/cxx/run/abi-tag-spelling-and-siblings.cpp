/* [abi:mangle.abi-tag]: __abi_tag__ names the tag as abi_tag does; a
   sibling attribute that depends on T is not analysed at the template. */
template<class U> struct __attribute__((__abi_tag__("Y"))) B {};
template<class T> struct __attribute__((abi_tag("X"), aligned(sizeof(T)))) A {};
B<int> *g() { return 0; }
int main() { return g() != 0; }
