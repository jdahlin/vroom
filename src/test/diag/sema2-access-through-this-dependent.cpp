/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.access.base]/6, [class.mfct.non-static]/3: T::x of a non-static
   member of a base T of this class converts `this` to T at instantiation as
   where it is written; &T::x converts nothing; clang's verdicts */
struct Base {
    int open = 1;

  protected:
    int kept = 2;
};

struct Public : Base {};
struct Hidden : private Base {};

template <class T> struct ThroughPublic : Public {
    int read()
    {
        return T::kept + T::open + sizeof(T::kept);
    }
};

template <class T> struct ThroughHidden : Hidden {
    int read()
    {
        return T::open;
    }
    auto address()
    {
        return &T::open;
    }
};

int main()
{
    return ThroughPublic<Base>().read() + ThroughHidden<Base>().read() +
           (ThroughHidden<Base>().address() != nullptr);
}
