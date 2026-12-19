/* cxx-run-flags: -std=c++20 */
// [expr.delete]/11: the cv-qualifiers of the deleted object are ignored, an array's
// being its element's (libstdc++ default_delete<const int[][2]>).
int main()
{
    int (*p)[2] = new int[3][2];
    p[2][1] = 5;
    int r = p[2][1];
    delete [] p;
    const int (*q)[2] = new const int[2][2]();
    delete [] q;
    return r == 5 ? 0 : 1;
}
