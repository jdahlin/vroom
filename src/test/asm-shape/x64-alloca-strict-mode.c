/* clang: in a strict mode alloca is a function of the program's; __builtin_alloca is the builtin in any.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -std=c11
 * MATCH: named: \tcallq\talloca@PLT\n
 * MATCH: builtin: \tsubq\t%r\w+, %rsp\n(?:.*\n)*?\tcallq\ttaken@PLT\n
 */
void *alloca(unsigned long);
void taken(void *);
void named(int n)
{
    taken(alloca(n));
}
void builtin(int n)
{
    taken(__builtin_alloca(n));
}
