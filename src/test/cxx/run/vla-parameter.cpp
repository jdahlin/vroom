// (clang's extension) a parameter's array bound reads an earlier
// parameter: the array adjusts to a pointer ([dcl.fct]/5)
int sum(int n, int v[n])
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += v[i];
    return s;
}

int main()
{
    int a[3] = {1, 2, 3};
    return sum(3, a) == 6 ? 0 : 1;
}
