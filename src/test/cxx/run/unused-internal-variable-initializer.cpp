/* cxx-run-flags: -std=c++14 */
/* An internal variable nothing uses (but an unevaluated sizeof) with an
   initializer that has no side effect has no code, nor has what it reads;
   one a function uses keeps its initialization. */
static int n = 0;
static const int unused = n;
static int counter = 5;
static int used = counter + 1;
int size = sizeof(unused);

int main()
{
    if (used != 6 || size != 4)
        return 1;
    return 0;
}
