/* diag-flags: -x c++ -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wshadow -Wno-writable-strings -Werror */
/* more -W options than any fixed table: the last ones count too */
void f(char *);
void g()
{
    f("x");
}
