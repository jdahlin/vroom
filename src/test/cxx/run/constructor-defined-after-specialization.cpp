/* [temp.inst]/4: a constructor of a class template's specialization that
   exists before the constructor's out-of-class definition is instantiated
   only when used: the unused ones' static_asserts do not fire, the used
   ones are emitted, one of them used before its definition (V8's
   TaggedMember<Map> and tagged-field-inl.h) */
extern "C" int printf(const char *, ...);

struct Smi {};
struct Map {};

template <typename A, typename B> constexpr bool same = false;
template <typename A> constexpr bool same<A, A> = true;

template <typename T> struct Member {
    explicit Member(Smi value);
    Member(Smi value, int relaxed);
    Member(int value);
    Member(long value);
    ~Member();
    int payload = 0;
};

struct Holder {
    Member<Map> member{1};
};

static int early()
{
    Member<Map> m(2L);
    return m.payload;
}

template <typename T> Member<T>::Member(Smi) { static_assert(same<Smi, T>); }
template <typename T> Member<T>::Member(Smi, int)
{
    static_assert(same<Smi, T>);
}
template <typename T> Member<T>::Member(int value) : payload(value) {}
template <typename T> Member<T>::Member(long value) : payload(value * 3) {}
template <typename T> Member<T>::~Member() { printf("destroy %d\n", payload); }

int main()
{
    Holder h;
    printf("%d %d\n", h.member.payload, early());
    return 0;
}
