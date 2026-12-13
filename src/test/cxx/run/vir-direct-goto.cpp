// -fvir-cxx=only: goto forwards and backwards ([stmt.goto])
/* cxx-run-vflags: -fvir-cxx=only */
[[gnu::noinline]] int sum(int n)
{
    int total = 0;
again:
    if (n == 0)
        goto done;
    total += n--;
    goto again;
done:
    return total;
}
int main()
{
    return sum(8) != 36;
}
