// [expr.new]/6: new T[n][2][4] allocates n objects of type T[2][4].
int main()
{
    int n = 3;
    int(*p)[2][4] = new int[n][2][4];
    p[2][1][3] = 7;
    p[0][0][0] = 1;
    int r = p[2][1][3] + p[0][0][0] + static_cast<int>(sizeof(**p));
    delete[] p;
    return r == 7 + 1 + 16 ? 0 : 1;
}
