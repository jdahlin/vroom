/* [temp.dep.type]/9: in a template, a member of a specialization whose
   arguments do not depend is no dependent type, whatever its class template
   makes it of its own parameters: its members need no typename (Boost.Log's
   text_ipc_message_queue_backend) */
extern "C" int printf(const char *, ...);

template <class C> struct string {
    typedef unsigned short size_type;
    static const int value = 7;
    size_type size() const
    {
        return 3;
    }
};
template <class C, class R> struct backend {
    typedef string<C> string_type;
    struct inner {
        typedef string<R> other_type;
    };
    template <class T> struct rebind {
        typedef string<T> made;
    };
    int own()
    {
        typename string_type::size_type size = string_type().size();
        return size * int(sizeof(size));
    }
};

template <class Q> struct queue : backend<char, int> {
    typedef backend<char, int> base_type;
    typedef base_type::string_type string_type;
    typedef backend<char, int>::inner::other_type other_type;
    int consume(string_type const &message)
    {
        typedef typename Q::size_type size_type;
        const string_type::size_type size = message.size();
        other_type::size_type other = 1;
        backend<char, int>::string_type::size_type direct = 2;
        size_type wide = size;
        return int(sizeof(size)) + int(sizeof(other)) * 10 +
               int(sizeof(direct)) * 100 + int(sizeof(wide)) * 1000;
    }
    /* (still dependent) */
    int depends(int less)
    {
        typedef backend<char, Q> of_parameter;
        typedef typename of_parameter::string_type s;
        typename of_parameter::inner::other_type::size_type size = 5;
        typename of_parameter::template rebind<
            backend<char, int>::string_type>::made::size_type last = 6;
        return (of_parameter::string_type::value < less) + size + last +
               int(sizeof(typename s::size_type));
    }
};

struct wide_queue {
    typedef unsigned long long size_type;
};

int main()
{
    queue<wide_queue> q;
    printf("%d %d %d\n", q.consume(string<char>()), q.depends(8), q.own());
    return 0;
}
