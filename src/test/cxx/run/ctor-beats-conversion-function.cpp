/* [over.match.best]/2: static_cast<Ex>(ic) direct-initializes Ex; the
   deleted constructor Ex(IC) is an identity match and beats the copy or move
   constructor reached through IC's conversion function, so the cast is
   ill-formed.  Ex(int) alone leaves the conversion function's result. */
struct EC;
struct IC;
struct Ex {
    explicit Ex(int);
    explicit Ex(EC);
    explicit Ex(IC) = delete;
};
struct IC {
    operator Ex() const;
};
struct Ok {
    explicit Ok(int v) : value(v) {}
    int value;
};
struct Maker {
    operator Ok() const { return Ok(7); }
};
template <class T> T make();
template <class T, class U>
concept castable = requires { static_cast<U>(make<T>()); };

static_assert(__is_convertible(IC, Ex));
static_assert(!castable<IC, Ex>);
static_assert(castable<Maker, Ok>);

int main()
{
    Ok o = static_cast<Ok>(Maker());
    if (o.value != 7)
        return 1;
    return 0;
}
