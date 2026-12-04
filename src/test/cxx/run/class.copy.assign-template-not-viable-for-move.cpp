/* [class.copy.assign]/12 with [temp.deduct]/8: the implicit move
   assignment moves a subobject by what overload resolution selects for an
   xvalue of its class; a forwarding operator= template whose
   specialization for that class fails substitution (llvm::StringRef's
   operator=(T&&) = delete, enabled for std::string alone) is no
   candidate, so the subobject's defaulted copy assignment assigns
   (llvm::MemoryBufferRef's two StringRefs, `Buf = F->getMemoryBufferRef()`
   in ELFObjectFileTest.cpp) */
extern "C" int printf(const char *, ...);

template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> {
    using type = T;
};
template <class A, class B> struct is_same {
    static constexpr bool value = false;
};
template <class A> struct is_same<A, A> {
    static constexpr bool value = true;
};

struct Text {};

struct Ref {
    const char *data;
    unsigned long length;
    Ref(const char *d, unsigned long n) : data(d), length(n) {}
    template <typename T>
    typename enable_if<is_same<T, Text>::value, Ref>::type &
    operator=(T &&) = delete;
};

struct BufferRef {
    Ref buffer;
    Ref name;
    BufferRef(Ref b, Ref n) : buffer(b), name(n) {}
};

BufferRef make(int which)
{
    if (which)
        return BufferRef(Ref("second", 6), Ref("b", 1));
    return BufferRef(Ref("first", 5), Ref("a", 1));
}

int main()
{
    BufferRef buf = make(0);
    printf("%s %lu %s\n", buf.buffer.data, buf.buffer.length, buf.name.data);
    buf = make(1);
    printf("%s %lu %s\n", buf.buffer.data, buf.buffer.length, buf.name.data);
    return 0;
}
