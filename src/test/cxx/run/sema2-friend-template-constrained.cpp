/* cxx-run-flags: -std=c++20 -fsema2 */
/* a constrained friend template declaration in a class template of a
   namespace's template ([temp.friend]) */
template <class T>
concept tagged = requires { T::tag; };

template <class Self, class R>
    requires tagged<Self>
constexpr int apply(R r, const Self &self);

template <class D> struct Closure {
  private:
    int secret = 3;
    template <class Self, class R>
        requires tagged<Self>
    friend constexpr int apply(R r, const Self &self);
};

template <class Self, class R>
    requires tagged<Self>
constexpr int apply(R r, const Self &self)
{
    return r + self.secret;
}

struct Twice : Closure<Twice> {
    static constexpr int tag = 1;
};

int main()
{
    static_assert(apply(1, Twice()) == 4);
    Twice t;
    if (apply(2, t) != 5)
        return 1;
    return 0;
}
