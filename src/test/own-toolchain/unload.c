//% units unload-library.cpp
/* A shared object runs its destructors when it is closed, not at the program's
   end: first its destructor functions, then those of its static objects. */
#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>

int main(int count, char **words)
{
    int closed = 0;
    void *library = count > 1 ? dlopen(words[1], RTLD_NOW) : 0;
    if (!library) {
        printf("%s\n", dlerror());
        return 1;
    }
    void (*watch)(int *) = (void (*)(int *))dlsym(library, "watch");
    if (!watch)
        return 2;
    if (!dlsym(library, "quotient") || dlsym(library, "__divti3") || dlsym(library, "__dso_handle"))
        return 4;
    watch(&closed);
    if (dlclose(library) || closed != 2) {
        /* (at once: what the library left behind would run code that is gone) */
        static const char message[] = "nothing called __cxa_finalize\n";
        (void)!write(1, message, sizeof message - 1);
        _exit(3);
    }
    return 0;
}
