/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [conv.bool]/1: a pointer that is not null converts to true,
   which main's return promotes to 1 ([conv.prom]/6) */
int object;
bool not_null(int *p)
{
    return p;
}
int main()
{
    return not_null(&object);
}
