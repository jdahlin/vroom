// goto *&&label within a handler, with a nested function body between the
// two: the lambda's analysis keeps the enclosing handler's jump region
/* cxx-run-flags: -fexceptions */
/* cxx-run-symbols-differ: vcc names its LSDA and personality reference with
   local labels, clang -O0 with symbols */
int main()
{
    int n = 0;
    try {
        throw 1;
    } catch (...) {
        goto *&&here;
        [] {}();
    here:
        n = 1;
    }
    return n - 1;
}
