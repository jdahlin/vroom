// A static data member and a function of a class template defined outside it with a
// global, multi-namespace qualifier (boost/parameter/keyword.hpp).
namespace boost { namespace parameter {
template <class Tag> struct keyword {
    static keyword<Tag> const instance;
    int v = 3;
    int twice() const;
};
template <class Tag>
::boost::parameter::keyword<Tag> const ::boost::parameter
::keyword<Tag>::instance = ::boost::parameter::keyword<Tag>();
template <class Tag>
int ::boost::parameter::keyword<Tag>::twice() const { return v * 2; }
}}
struct T {};
int main()
{
    const boost::parameter::keyword<T> &k = boost::parameter::keyword<T>::instance;
    return k.v == 3 && k.twice() == 6 ? 0 : 1;
}
