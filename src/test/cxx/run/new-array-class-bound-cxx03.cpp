/* C++11 [expr.new]/6: an array bound of class type is converted by its
   one conversion function to an integral type; before C++11 clang's
   extension (CWG 299) */
/* cxx-run-flags: -std=c++98 -Wno-c++11-extensions */
struct Count {
    int n;
    operator int() const { return n; }
};

int main()
{
    Count c;
    c.n = 5;
    int *p = new int[c];
    for (int i = 0; i < 5; i++)
        p[i] = i * 3;
    int sum = 0;
    for (int i = 0; i < 5; i++)
        sum += p[i];
    delete[] p;
    if (sum != 30)
        return 1;
    return 0;
}
