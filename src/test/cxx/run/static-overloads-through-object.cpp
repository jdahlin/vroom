// [expr.ref]/6.3, [over.call.func]: an overloaded static member function
// called through an object, which is still evaluated.
struct s {
    static int f() { return 1; }
    static int f(int x) { return x; }
};
static int evaluated;
struct p {
    s v;
    s *get()
    {
        evaluated++;
        return &v;
    }
};
template <class T> int both(T *t) { return t->f() + t->f(2); }
int main()
{
    p o;
    int r = o.get()->f() + o.v.f(3);
    r += both(o.get());
    return r + evaluated * 10 - 27;
}
