/* [class.access.base]/6, [namespace.udecl]/19: a public using-declaration of a
   private base's member (function or template) names it in the derived
   class, and the object converts to the base for the call (googletest's
   FlatTuple::Get) */
struct base {
    int v = 5;
    int get() const { return v; }
    template <int I> int at() const { return v + I; }
};
class tuple : private base {
  public:
    using base::get;
    using base::at;
};
struct user {
    tuple t;
    int f() const { return t.get() + t.template at<1>(); }
};
int main() { user u; return u.f() == 11 ? 0 : 1; }
