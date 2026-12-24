/* [class.friend]/6, [namespace.memdef]/3: a friend declaration in a class
   declares a function of the innermost enclosing namespace, not the class's
   own static member of the same name and parameters */
struct S {
    static int f(int) { return 1; }
    friend void f(int);
    static int g(S &) { return 2; }
    friend int g(S &);

  private:
    int secret = 5;
};
static S object;
void f(int value)
{
    object.secret = value;
}
int g(S &s)
{
    return s.secret;
}
int main()
{
    f(7);
    if (S::f(0) != 1 || S::g(object) != 2)
        return 1;
    return g(object) - 7;
}
