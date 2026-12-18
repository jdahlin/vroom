/* [ext:gnu_local_labels] an asm goto names a __label__ label by its written
   symbolic name, also where an earlier block declared the same name. */
int pick(int x)
{
    int r = 0;
    {
        __label__ L;
        goto L;
    L:;
    }
    {
        __label__ L;
        asm goto("test %0, %0; jz %l[L]" : : "r"(x) : "cc" : L);
        r = 1;
    L:;
    }
    return r;
}

int main()
{
    return pick(0) == 0 && pick(5) == 1 ? 0 : 1;
}
