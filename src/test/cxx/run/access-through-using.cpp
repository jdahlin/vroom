// [namespace.udecl]/19, [class.access.base]/5: a member that a private base
// makes public with a using-declaration is public there, in a class derived
// from it too (WebKit's Vector : VectorBuffer : VectorBufferBase).
template <class T> class storage {
public:
    int capacity() const { return 7; }
    int size() const { return count; }

protected:
    int count = 3;
};

template <class T> class buffer : private storage<T> {
    typedef storage<T> base;

public:
    using base::capacity;

protected:
    using base::size;
};

template <class T> class vector : private buffer<T> {
    typedef buffer<T> base;

public:
    int capacity() const { return base::capacity(); }
    int size() const { return base::size(); }
};

// [class.access.base]/5: a protected member of a private base, in the
// unevaluated operand of a static member function (its StringImpl)
struct shape {
protected:
    short flags = 0;
};
class text : private shape {
public:
    template <class T> static constexpr int named() { return sizeof(T) * sizeof(text::flags); }
    static int found() { return sizeof(flags); }
};

int main()
{
    vector<int> v;
    return v.capacity() + v.size() + text::named<int>() + text::found() - 20;
}
