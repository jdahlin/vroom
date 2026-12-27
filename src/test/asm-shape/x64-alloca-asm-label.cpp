/* [impl.clang] an asm label on a later declaration of alloca, too, names a function of the program's.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -std=gnu++20
 * MATCH: caller: \tcallq\tpool_alloca@PLT\n
 */
extern "C" void *alloca(unsigned long);
extern "C" void *alloca(unsigned long) __asm__("pool_alloca");
extern "C" void taken(void *);
extern "C" void caller(int n)
{
    taken(alloca(n));
}
