/* [temp.deduct.partial]/12: neither template is at least as specialized as the other: T has no value from the first's
   types, and B would be two types */
struct Kind {
    enum Enum { First };
};
template <class B> void both(B, B);
template <class T = Kind, class U> void both(typename T::Enum, U);
void f()
{
    both(Kind::First, Kind::First);
}
