/* [temp.pre]/2: a variable template declared extern before and after its
   definition is one template: its specializations are the definition's. */
/* cxx-run-flags: -std=c++14 */
template <typename T> extern T v;
template <typename T> extern T v;
template <typename T> T v = T(7);
template <typename T> extern T v;
template <typename T> T w = T(3);
template <typename T> extern T w;
int main()
{
    v<int> += 1;
    if (v<int> != 8 || v<long> != 7)
        return 1;
    if (w<short> != 3)
        return 2;
    return 0;
}
