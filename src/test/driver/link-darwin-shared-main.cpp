/* a program and a dynamic library that vlink linked, and a bundle it opens (argv[1]): exceptions, inline
   functions and variables, thread-local variables and vtables are one across the images; a hidden name is not
   exported.  Exits 0 when all holds, else with the number of the first check that does not. */
#include "link-darwin-shared.h"

#include <dlfcn.h>
#include <stdexcept>
#include <string.h>

namespace
{

struct Square : Shape {
    int area() const override
    {
        return 9;
    }
};

int caught(int which)
{
    try {
        library_throw(which);
    } catch (const Failure &failure) {
        return failure.code;
    } catch (const Wrapped<int> &wrapped) {
        return wrapped.value;
    } catch (const std::exception &e) {
        return strcmp(e.what(), "from the library");
    }
    return -1;
}

} // namespace

int main(int argc, char **argv)
{
    if (caught(1) != 7)
        return 1;
    if (caught(2) != 12)
        return 2;
    if (caught(3) != 0)
        return 3;
    counter();
    library_counter();
    if (counter() != 3)
        return 4;
    if (library_shared_variable() != &shared_variable)
        return 5;
    per_thread = 8;
    if (*library_per_thread() != 8)
        return 6;
    if (exported_value != 41)
        return 7;
    if (library_counter_address() != counter)
        return 8;
    Square square;
    const Shape &shape = square;
    if (shape.area() != 9)
        return 9;
    if (argc < 2)
        return 0;
    void *bundle = dlopen(argv[1], RTLD_NOW);
    if (!bundle)
        return 10;
    auto *entry = reinterpret_cast<int (*)(int)>(dlsym(bundle, "plugin_entry"));
    if (!entry || entry(1) != 8)
        return 11;
    if (dlsym(bundle, "_Z12hidden_sevenv"))
        return 12;
    auto *count =
        reinterpret_cast<int (*)()>(dlsym(bundle, "_Z15library_counterv"));
    if (!count || count() != 4)
        return 13;
    return 0;
}
