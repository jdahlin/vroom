//: goto forwards and backwards ([stmt.goto])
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
