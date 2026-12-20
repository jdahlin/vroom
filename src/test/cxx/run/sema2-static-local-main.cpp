/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: a static local of main is _ZZ4mainE1k, main's encoding its
   name alone (clang, GCC), as the .symbols file (clang's) says.  Exit
   status 3. */
int main()
{
    static int k = 3;
    return k;
}
