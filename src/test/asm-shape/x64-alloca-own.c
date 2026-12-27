/* clang: an alloca of another type is the program's, and _alloca is a builtin with -fms-extensions alone.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -fms-anonymous-structs
 * MATCH: other_type: \tcallq\talloca@PLT\n
 * MATCH: microsoft: \tcallq\t_alloca@PLT\n
 */
void *alloca(int);
void *_alloca(unsigned long);
void taken(void *);
void other_type(int n)
{
    taken(alloca(n));
}
void microsoft(int n)
{
    taken(_alloca(n));
}
