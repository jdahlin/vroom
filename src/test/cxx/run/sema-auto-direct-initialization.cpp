// [dcl.type.auto.deduct]/4, [dcl.init]/16: a variable of a deduced type is
// initialized as its initializer is written: x(a) and x{a} directly, which an
// explicit constructor takes part in.
struct Data {
    int how = 0;
    Data() = default;
    explicit Data(const Data &) : how(1) {}
    Data(Data &&) = default;
};
struct Holder {
    Data data;
    const Data &get() const { return data; }
};
template <class T> int instantiated(const T &from)
{
    auto parenthesized(from.get());
    const auto braced{from.get()};
    auto closure = [made(from.get()), list{from.get()}] {
        return made.how + list.how;
    };
    return parenthesized.how + braced.how + closure();
}
static Data source;
template <class T> auto variable(static_cast<const T &>(source));

int main()
{
    Holder holder;
    auto parenthesized(holder.get());
    auto braced{holder.get()};
    auto closure = [made(holder.get())] { return made.how; };
    if (parenthesized.how + braced.how + closure() != 3)
        return 1;
    if (instantiated(holder) != 4)
        return 2;
    return variable<Data>.how != 1;
}
