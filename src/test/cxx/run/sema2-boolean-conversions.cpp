/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [conv.bool]/1: "A zero value ... is converted to false; any
   other value is converted to true", not truncated: 256, whose low byte
   is zero, is true at run time; [conv.prom]/6: true promotes to 1.
   The exit status is 1 only if every step holds. */
int two_five_six = 256;
bool truth(long long v)
{
    return v;
}
int from_bool(bool b)
{
    return b;
}
long long widen(int v)
{
    return v;
}
int main()
{
    int *pointer = &two_five_six;
    return from_bool(truth(widen(*pointer)));
}
