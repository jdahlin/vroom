//% units two-images-library.cpp
/* An exception through a shared object that has an unwinder of its own: before libgcc_s.so.1 is
   loaded ours unwinds, afterwards that one does, for both images. */
#include <dlfcn.h>
#include <stdlib.h>

static void throws()
{
    throw 7;
}

static int through(int (*carry)(void (*)()))
{
    try {
        return carry(throws);
    } catch (int value) {
        return value;
    }
}

int main(int count, char **words)
{
    void *library = count > 1 ? dlopen(words[1], RTLD_NOW) : nullptr;
    if (!library)
        return 1;
    auto carry = reinterpret_cast<int (*)(void (*)())>(dlsym(library, "carry"));
    auto carried = reinterpret_cast<int (*)()>(dlsym(library, "carried"));
    if (!carry || !carried)
        return 2;
    if (dlsym(library, "_Unwind_Resume"))
        return 3; /* (it must not export its unwinder) */
    if (through(carry) != 7 || carried() != 1)
        return 4;
    if (!dlopen("libgcc_s.so.1", RTLD_LAZY))
        return 0;
    if (through(carry) != 7 || carried() != 2)
        return 5;
    return 0;
}
