/* vtest suite debug-values: the direct builder's scopes: variables of one name
   in sibling blocks, a for's init-statement, an if's init-statement and
   condition declaration are told apart */
static int total;

__attribute__((noinline)) static int work(int n)
{
    int outer = n;
    {
        int same = outer + 1;
        total += same;
    }
    for (int i = 0; i < 3; i++) {
        long same = i * 100;
        if (int seen = static_cast<int>(same) + 1; seen > 200) {
            int inner = static_cast<int>(same) + 7;
            total += inner; /* STOP */
        }
    }
    {
        int same = 5;
        total += same;
    }
    return total + outer;
}

int main()
{
    return work(10) == 0;
}
/* PRINT outer same inner i seen n */
