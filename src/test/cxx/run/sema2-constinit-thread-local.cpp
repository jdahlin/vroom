/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.constinit]/1: a block-scope thread_local variable has thread storage
   duration without being written static */
static int &counter()
{
    constinit thread_local int n = 40;
    return n;
}

int main()
{
    counter()++;
    counter()++;
    return counter() - 42;
}
