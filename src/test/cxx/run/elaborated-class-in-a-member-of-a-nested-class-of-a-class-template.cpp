/* [basic.scope.pdecl]/7.2, [temp.inst]: `const struct tag &` in a member
   function parameter of a member class of a class template declares tag in
   the namespace around; the instantiation of the template uses it
   (Boost.Cobalt's channel<T>::write_op::await_resume(const struct
   as_result_tag &), which made boost::intrusive::list<write_op> fail) */
template <class T> struct box {
    struct op {
        T value;
        int f(const struct tag &) const
        {
            return value;
        }
    };
    op make(T v) const
    {
        return op{v};
    }
};

/* (defined after the template: the instance finds it) */
struct later_tag {};

template <class T> struct holder {
    struct op {
        T value;
        int g(const struct later_tag &) const
        {
            return value;
        }
    };
    op q;
};

int main()
{
    box<int> b;
    holder<int> h{};
    return b.make(0).value + h.q.value;
}
