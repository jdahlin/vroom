/* [over.ics.rank]/3.1.2: of list conversions to arrays of one element
   type, the one initializing fewer elements is better, and of the same
   count one to an array of known bound; [dcl.init.list]/3.10: a reference
   to an array of unknown bound binds a temporary of the list's length */
int f(int (&&a)[]) { return 100 + a[0]; }
int f(double (&&a)[]) { return 200 + static_cast<int>(a[0]); }
int f(int (&&a)[2]) { return 300 + a[0] + a[1]; }
int size(const int (&a)[]) { return a[0] + a[1] + a[2]; }
int main()
{
    if (f({1}) != 101)
        return 1;
    if (f({1.0}) != 201)
        return 2;
    if (f({1.0, 2.0}) != 201)
        return 3;
    if (f({1, 2}) != 303)
        return 4;
    if (size({4, 5, 6}) != 15)
        return 5;
    return 0;
}
