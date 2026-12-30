/* [ext:clang_musttail]: types that differ in qualification alone match
   (clang's CodeGenCXX/fake-use-musttail.cpp, GCC's opt/pr119614.C) */
static char text[] = "ab";
__attribute__((noinline)) char *second(int *p, char *s)
{
    return s + *p;
}
__attribute__((noinline)) const char *forwarded(int *p, const char *)
{
    [[clang::musttail]] return second(p, text);
}
int main()
{
    int one = 1;
    return *forwarded(&one, "") != 'b';
}
