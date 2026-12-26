/* clang: on Windows, too, alloca is a function of the program's with -fno-builtin-alloca.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O1
 * FLAGS: -fno-builtin-alloca
 * MATCH: caller: \tcallq\talloca\n
 */
void *alloca(unsigned long long);
void taken(void *);
void caller(int n)
{
    taken(alloca(n));
}
