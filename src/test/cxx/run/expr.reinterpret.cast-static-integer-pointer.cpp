/* [expr.reinterpret.cast]/5, [basic.start.static]/2: a static pointer
   initialized from a constant integer cast to a pointer and converted to a
   pointer to const is constant data (LLVM's EPCGenericMemoryAccessTest). */
typedef unsigned long uintptr_t;

struct Holder {
    static const void *Pointer;
};

const void *Holder::Pointer = reinterpret_cast<void *>(uintptr_t(0x6));
const void *Plain = reinterpret_cast<void *>(uintptr_t(0x7));

int main()
{
    if (Holder::Pointer != reinterpret_cast<void *>(6))
        return 1;
    if (Plain != reinterpret_cast<void *>(7))
        return 2;
    return 0;
}
