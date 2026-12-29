/* An address that is computed as an integer is folded into its accesses as a pointer's is: V8's tagged
 * pointers are one more than their address, and each field read was `subq $1` and an lea or a displacement of
 * its own (7,057 of them in elements.cc, none by clang).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * COUNT: _Z6fieldsm: sub|lea: 0
 * MATCH: _Z6fieldsm: 47\(%rdi\)(.|\n)*11\(%rdi\)
 * COUNT: _Z7elementmm: sub|lea|sh|add: 0
 * MATCH: _Z7elementmm: 7\(%rdi,%rsi,4\)
 * MATCH: _Z6atomicmi: %esi, 7\(%rdi\)
 */
using Address = unsigned long;
template <class T> T &at(Address address)
{
    return *reinterpret_cast<T *>(address);
}
int fields(Address tagged)
{
    const Address object = tagged - 1;
    return at<int>(object + 48) ^ at<int>(object + 12);
}
int element(Address tagged, Address index)
{
    return at<int>(tagged - 1 + 8 + index * 4);
}
void atomic(Address tagged, int value)
{
    __atomic_store_n(&at<int>(tagged - 1 + 8), value, __ATOMIC_RELAXED);
}
