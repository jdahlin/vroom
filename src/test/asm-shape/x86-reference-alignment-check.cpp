/* [dcl.ref]/5: a reference is bound to an object, so its address is a multiple
 * of the type's alignment: a library's check of that is known to hold (libc++'s
 * atomic_ref has one in each constructor).  A pointer promises nothing, and a
 * packed class's member is not aligned.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * COUNT: _Z9referenceRi: and|test|call: 0
 * MATCH: _Z7pointerPi: call
 * MATCH: _Z6packedR6Packed: call
 */
void bad();

int reference(int &r)
{
    if (reinterpret_cast<unsigned long>(&r) & (alignof(int) - 1))
        bad();
    return r;
}

int pointer(int *p)
{
    if (reinterpret_cast<unsigned long>(p) & (alignof(int) - 1))
        bad();
    return *p;
}

struct __attribute__((packed)) Packed {
    char c;
    int i;
};

int packed(Packed &p)
{
    if (reinterpret_cast<unsigned long>(&p) & (alignof(int) - 1))
        bad();
    return p.c;
}
