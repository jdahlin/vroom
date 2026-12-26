/* [impl.clang] -fno-builtin-alloca: alloca is a function of the program's, another file's.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -std=gnu++20 -fno-builtin-alloca
 * MATCH: caller: \tcallq\talloca@PLT\n
 */
extern "C" void *alloca(unsigned long);
extern "C" void taken(void *);
extern "C" void caller(int n)
{
    taken(alloca(n));
}
