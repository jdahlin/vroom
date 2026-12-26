/* [abi:mangle.constraints]: the requires-clause of a member of a class template names the class's parameters and the
   function's, in simple, compound and nested requirements */
template <class A, class B> concept Same = __is_same(A, B);
template <class T> struct Vector {
    using pointer = T *;
    using const_pointer = const T *;
    T *data();
    const T *data() const;
    int size() const;
};
template <class C> struct Traits {
    static auto *get(C &c)
        requires requires {
            { c.data() } -> Same<typename C::pointer>;
        }
    {
        return c.data();
    }
    static const auto *get(const C &c)
        requires requires {
            { c.data() } -> Same<typename C::const_pointer>;
        }
    {
        return c.data();
    }
    static int simple(C &c)
        requires requires { c.data(); }
    {
        return 1;
    }
    static int plain(C &c)
        requires(sizeof(c.data()) == 8)
    {
        return 1;
    }
    static int own(C &c, int x)
        requires requires(int y) {
            c.data();
            y + x;
        }
    {
        return 1;
    }
    int nested(C *c) const
        requires requires { requires sizeof(c->size()) == 4; }
    {
        return 2;
    }
    template <class U>
    int both(C &c, U u)
        requires requires {
            c.data();
            u + 1;
        }
    {
        return 3;
    }
};
int all(Vector<int> &v, const Vector<int> &w)
{
    using T = Traits<Vector<int>>;
    return *T::get(v) + *T::get(w) + T::simple(v) + T::plain(v) + T::own(v, 1) + T().nested(&v) + T().both(v, 1);
}
// MANGLE: _ZN6TraitsI6VectorIiEE3getERKS1_QrqXcldtfp_4dataER4SameINT_13const_pointerEEE
// MANGLE: _ZN6TraitsI6VectorIiEE3getERS1_QrqXcldtfp_4dataER4SameINT_7pointerEEE
// MANGLE: _ZN6TraitsI6VectorIiEE3ownERS1_iQrQi_XcldtfL0p_4dataEXplfp_fL0p0_E
// MANGLE: _ZN6TraitsI6VectorIiEE4bothIiEEiRS1_T_QrqXcldtfp_4dataEXplfp0_Li1EE
// MANGLE: _ZN6TraitsI6VectorIiEE5plainERS1_Qeqszcldtfp_4dataELi8E
// MANGLE: _ZN6TraitsI6VectorIiEE6simpleERS1_QrqXcldtfp_4dataEE
// MANGLE: _ZNK6TraitsI6VectorIiEE6nestedEPS1_QrqQeqszclptfp_4sizeELi4EE
