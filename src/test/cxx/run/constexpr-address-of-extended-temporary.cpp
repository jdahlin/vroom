// The address of a temporary a static reference extends is an address
// constant ([class.temporary]/6, [expr.const]/13): p is &r's referent.
const int &r = 7;
constexpr const int *p = &r;
int &&m = 8;
constexpr int *q = &m;

int main()
{
    if (p != &r || *p != 7 || q != &m || *q != 8)
        return 1;
    *q = 9;
    if (m != 9)
        return 2;
    return 0;
}
