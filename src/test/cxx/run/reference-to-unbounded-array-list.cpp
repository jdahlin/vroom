/* [dcl.init.list]/3.9, [conv.qual]/2: a reference to an array of unknown
   bound binds to an array of a known one that a list has */
// std: c++20
int arr[1] = {42};
int (&r)[]{arr};
struct A {
    int i;
};
A u[2] = {{1}, {2}};
A (&f()) [] { return {u}; } int main()
{
    return r[0] + f()[1].i - 44;
}
