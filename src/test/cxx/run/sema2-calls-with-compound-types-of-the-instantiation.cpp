/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* [temp.dep.type]/9: a compound type constructed from a member class of the
   current instantiation is dependent, and a call of a template with an
   argument of it is the instantiation's (V8's AsAtomicPointer) */
template <class S> struct Impl
{
    template <class T> static int by_value(T)
    {
        return helper<T>::result(1);
    }
    template <class T> static int by_reference(T &)
    {
        return helper<T>::result(1);
    }
    template <class U> struct helper
    {
        static int result(S v)
        {
            return v;
        }
    };
};
using P = Impl<long>;
template <class T> struct Box
{
    T *p;
};
template <int N> struct Set
{
    struct Bucket
    {
        int v;
    };
    Bucket *buckets[N]{};
    int data;
    void take(Bucket)
    {
    }
    int go()
    {
        Bucket **pointer = buckets;
        Bucket *(*returns)() = nullptr;
        void (*takes)(Bucket *) = nullptr;
        int Bucket::*member = &Bucket::v;
        Box<Bucket *> box{};
        return P::by_value(pointer) + P::by_value(&buckets) +
               P::by_reference(buckets) + P::by_value(returns) +
               P::by_value(takes) + P::by_value(member) +
               P::by_value(&Set::data) + P::by_value(&Set::take) +
               P::by_value(&box);
    }
};
int main()
{
    Set<4> four;
    Set<5> five;
    return four.go() + five.go() - 18;
}
