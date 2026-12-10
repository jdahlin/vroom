/* cxx-run-flags: -std=c++14 */
/* a variable template of array type declared without its bound, then
   defined with an initializer that gives it */
template<typename T> extern T var[];
template<typename T> T var[] = {1, 2, 3};
int main()
{
    if (sizeof(var<int>) != 3 * sizeof(int))
        return 1;
    if (var<long>[2] != 3)
        return 2;
    return 0;
}
