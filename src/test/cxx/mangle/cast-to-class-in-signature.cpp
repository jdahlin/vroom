/* [abi:expressions]: a cast to a class in a signature is written as it is in
   the source: without the constructor's default arguments, and as the same
   cast when the class is a member of a class template (Boost.Asio's
   initiations) */
struct View {
};
struct Allocator {
    Allocator();
    Allocator(int);
    ~Allocator();
};
template <class T, class... Arguments> auto init(T, Arguments &&...) -> T;

struct Text {
    template <class A = Allocator>
    explicit Text(const View &, const A &a = A());
    ~Text();
};
struct Two {
    Two(const View &, const Allocator &a = Allocator());
};
template <class T>
auto cast(T t, View v) -> decltype(init<T>(t, static_cast<Text>(v)))
{
    return t;
}
template <class T> auto call(T t, View v) -> decltype(init<T>(t, Two(v)))
{
    return t;
}
template <class T> auto list(T t, View v) -> decltype(init<T>(t, Two{v}))
{
    return t;
}

/* (an implicit conversion of a clause or an argument is not written) */
struct Holder {
    Allocator a;
    int more;
};
int of_object(Allocator);
template <class T>
auto copied(T t, Allocator &a) -> decltype(init<T>(t, Holder{a, 1}))
{
    return t;
}
template <class T>
auto converted(T t, int i) -> decltype(init<T>(t, Holder{i, i}))
{
    return t;
}
template <class T>
auto moved(T t, Allocator &a)
    -> decltype(init<T>(t, Holder{static_cast<Allocator &&>(a), 1}))
{
    return t;
}
template <class T>
auto passed(T t, Allocator &a) -> decltype(init<T>(t, of_object(a)))
{
    return t;
}

template <class X> struct Stream {
    struct Initiate {
        Initiate(Stream *);
        Initiate(Stream &, int = 1);
    };
    struct Aggregate {
        Stream &stream;
        int more = 0;
    };
    template <class T> auto call(T t) -> decltype(init<T>(t, Initiate(this)))
    {
        return t;
    }
    template <class T>
    auto called_of_two(T t) -> decltype(init<T>(t, Initiate(*this, 2)))
    {
        return t;
    }
    template <class T>
    auto defaulted(T t) -> decltype(init<T>(t, Initiate(*this)))
    {
        return t;
    }
    template <class T> auto list(T t) -> decltype(init<T>(t, Initiate{*this}))
    {
        return t;
    }
    template <class T>
    auto aggregate(T t) -> decltype(init<T>(t, Aggregate{*this}))
    {
        return t;
    }
    template <class T>
    auto cast(T t) -> decltype(init<T>(t, static_cast<Initiate>(this)))
    {
        return t;
    }
};

void use(Stream<int> &stream, View view)
{
    cast(1, view);
    call(1, view);
    list(1, view);
    Allocator a;
    copied(1, a);
    converted(1, 2);
    moved(1, a);
    passed(1, a);
    stream.call(1);
    stream.called_of_two(1);
    stream.defaulted(1);
    stream.list(1);
    stream.aggregate(1);
    stream.cast(1);
}
// MANGLE: _Z4callIiEDTcl4initIT_Efp_cv3Twofp0_EES0_4View
// MANGLE: _Z4castIiEDTcl4initIT_Efp_sc4Textfp0_EES0_4View
// MANGLE: _Z4listIiEDTcl4initIT_Efp_tl3Twofp0_cv9Allocator_EEEES0_4View
// MANGLE: _Z5movedIiEDTcl4initIT_Efp_tl6Holdersc9Allocatorfp0_Li1EEEES0_RS2_
// MANGLE: _Z6copiedIiEDTcl4initIT_Efp_tl6Holderfp0_Li1EEEES0_R9Allocator
// MANGLE: _Z6passedIiEDTcl4initIT_Efp_clL_Z9of_object9AllocatorEfp0_EEES0_RS1_
// MANGLE: _Z9convertedIiEDTcl4initIT_Efp_tl6Holderfp0_fp0_EEES0_i
// MANGLE: _ZN6StreamIiE13called_of_twoIiEEDTcl4initIT_Efp_cvNS0_8InitiateE_defpTLi2EEEES2_
// MANGLE: _ZN6StreamIiE4callIiEEDTcl4initIT_Efp_cvNS0_8InitiateEfpTEES2_
// MANGLE: _ZN6StreamIiE4castIiEEDTcl4initIT_Efp_scNS0_8InitiateEfpTEES2_
// MANGLE: _ZN6StreamIiE4listIiEEDTcl4initIT_Efp_tlNS0_8InitiateEdefpTLi1EEEES2_
// MANGLE: _ZN6StreamIiE9aggregateIiEEDTcl4initIT_Efp_tlNS0_9AggregateEdefpTEEES2_
// MANGLE: _ZN6StreamIiE9defaultedIiEEDTcl4initIT_Efp_cvNS0_8InitiateEdefpTEES2_
