/* clang: in a strict mode an undeclared alloca is a function of the program's too.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -std=c89 -w
 * MATCH: caller: \tcallq\talloca(?:@PLT)?\n
 */
void taken(void *);
void caller(int n)
{
    taken((void *)alloca(n));
}
