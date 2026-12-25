/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: no cast goes from a virtual base, or from a base of one, to the
   derived class ([expr.static.cast]/2, /11), and the cast notation is that
   static_cast ([expr.cast]/4) */
struct Root { int m; };
struct V : Root {};
struct D : virtual V {};
struct E : D {};
struct Shared : virtual V {};
struct Nested : virtual Shared {};

void from_virtual(V *v, V &r)
{
    static_cast<D *>(v);
    static_cast<E &>(r);
    static_cast<D &&>(static_cast<V &&>(r));
    (D *)v;
    (const E &)r;
    typedef D *Pointer;
    (void)Pointer(v);
}

void from_base_of_virtual(Root *root, Shared *shared)
{
    static_cast<D *>(root);
    (E *)root;
    static_cast<Nested *>(shared);
}

void members(int V::*in_v, int D::*in_d, int Root::*in_root)
{
    static_cast<int D::*>(in_v);
    static_cast<int V::*>(in_d);
    (int E::*)in_root;
}

template <class To, class From> To cast(From *from)
{
    return static_cast<To>(from);
}
D *instantiated(V *v)
{
    return cast<D *>(v);
}

/* allowed: down to a class that has the base as a non-virtual one */
E *down(D *d)
{
    return static_cast<E *>(d);
}
V *up(E *e)
{
    return static_cast<V *>(e);
}
/* ... and the reinterpret_cast, which looks at no base */
D *reinterpreted(V *v)
{
    return reinterpret_cast<D *>(v);
}

struct Base { int m; };
struct Private : private Base {};
void accessibility(int Base::*base, int Private::*derived)
{
    (int Private::*)base;
    (int Base::*)derived;
    static_cast<int Private::*>(base);
}
