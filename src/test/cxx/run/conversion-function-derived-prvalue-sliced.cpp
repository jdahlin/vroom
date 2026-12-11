/* [dcl.init]/17.6.3, [over.match.copy]/1.2: a conversion function
   yielding a prvalue of a class derived from the target: its base
   subobject initializes the object (CWG59's A c1 = convert_to<B>()) */
/* cxx-run-flags: -std=c++98 */
struct A {
    int a;
};
struct B : A {
    int b;
};
struct convert_to_b {
    int v;
    operator B() const
    {
        B r;
        r.a = v;
        r.b = v + 1;
        return r;
    }
};
int main()
{
    convert_to_b c = {41};
    A x = c;
    return !(x.a == 41);
}
