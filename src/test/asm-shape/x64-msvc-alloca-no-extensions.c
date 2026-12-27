/* clang: with -fno-ms-extensions _alloca is a function of the program's.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O1
 * FLAGS: -fno-ms-extensions
 * MATCH: caller: \tcallq\t_alloca\n
 */
void *_alloca(unsigned long long);
void taken(void *);
void caller(int n)
{
    taken(_alloca(n));
}
