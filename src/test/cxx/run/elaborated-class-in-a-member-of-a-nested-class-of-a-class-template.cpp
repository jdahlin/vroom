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

int main()
{
    box<int> b;
    return b.make(0).value;
}
