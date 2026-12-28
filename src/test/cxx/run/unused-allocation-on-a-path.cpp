// [expr.new]/14: a call of a replaceable allocation function may be left out.  An object that nothing
// reads goes with its allocation, on the one path that makes it; what the function returns stays.
// (vtest vir-equiv compares the runs that do not allocate: its interpreter has no heap.)

__attribute__((noinline)) int counted(int n)
{
    int result = n ^ 3;
    if (n > 100) {
        int *unread = new int(n);
        delete unread;
        result++;
    }
    return result;
}

__attribute__((noinline)) int kept(int n)
{
    int result = n ^ 3;
    if (n > 100) {
        int *read = new int(n);
        result += *read;
        delete read;
    }
    return result;
}

int main()
{
    if (counted(5) != 6 || counted(101) != 103)
        return 1;
    if (kept(5) != 6 || kept(101) != 203)
        return 2;
    return 0;
}
