// The part of <iterator> that containers and algorithms need [iterator.synopsis].
//
// The concepts of C++20 and what is built on them are in <__v/iterator_concepts.h>.
#pragma once
#include <__v/base.h>

namespace std
{
inline namespace __v1
{

struct input_iterator_tag {};
struct output_iterator_tag {};
struct forward_iterator_tag : input_iterator_tag {};
struct bidirectional_iterator_tag : forward_iterator_tag {};
struct random_access_iterator_tag : bidirectional_iterator_tag {};
#if __cplusplus >= 202002L
struct contiguous_iterator_tag : random_access_iterator_tag {};
#endif

// [iterator.basic] of C++14, deprecated since and still in use
template <class _Category, class _Tp, class _Distance = ptrdiff_t,
          class _Pointer = _Tp *, class _Reference = _Tp &>
struct [[deprecated("write the five types out")]] iterator {
    using iterator_category = _Category;
    using value_type = _Tp;
    using difference_type = _Distance;
    using pointer = _Pointer;
    using reference = _Reference;
};

// [iterator.traits]
#if __cplusplus >= 202002L
template <class _Tp, class _Up>
concept __exactly = __is_same(_Tp, _Up);
#endif
template <class _It, class = void> struct __iterator_types {};
template <class _It>
struct __iterator_types<
    _It, void_t<typename _It::iterator_category, typename _It::value_type,
                typename _It::difference_type, typename _It::pointer,
                typename _It::reference>> {
    using iterator_category = typename _It::iterator_category;
    using value_type = typename _It::value_type;
    using difference_type = typename _It::difference_type;
    using pointer = typename _It::pointer;
    using reference = typename _It::reference;
};
#if __cplusplus >= 202002L
template <class _It>
concept __four_types = requires {
    typename _It::iterator_category;
    typename _It::value_type;
    typename _It::difference_type;
    typename _It::reference;
};
template <class _It>
    requires(!requires { typename _It::pointer; }) && __four_types<_It>
struct __iterator_types<_It, void> {
    using iterator_category = typename _It::iterator_category;
    using value_type = typename _It::value_type;
    using difference_type = typename _It::difference_type;
    using pointer = void;
    using reference = typename _It::reference;
};
// ... and of one that does not say them all, by what it can do [iterator.traits]/3.2
template <class _It> using __star = decltype(*declval<_It &>());
template <class _It>
concept __steps = __is_constructible(_It, const _It &) && requires(_It __i) {
    requires !__is_same(decltype(*__i), void);
    { ++__i } -> __exactly<_It &>;
    requires !__is_same(decltype(*__i++), void);
};
template <class _It>
concept __reads = __steps<_It> && requires(const _It &__a) {
    typename _It::value_type;
    typename _It::difference_type;
    static_cast<bool>(__a == __a);
    static_cast<bool>(__a != __a);
};
template <class _It>
concept __reads_again =
    __is_constructible(_It) && __is_reference(__star<_It>) &&
    __is_same(__remove_cvref(__star<_It>), typename _It::value_type) &&
    requires(_It __i) {
        { *__i++ } -> __exactly<__star<_It>>;
    };
template <class _It>
concept __reads_back = __reads_again<_It> && requires(_It __i) {
    { --__i } -> __exactly<_It &>;
    { *__i-- } -> __exactly<__star<_It>>;
};
template <class _It>
concept __reads_anywhere =
    __reads_back<_It> &&
    requires(_It __i, const _It &__a, typename _It::difference_type __n) {
        { __i += __n } -> __exactly<_It &>;
        { __i -= __n } -> __exactly<_It &>;
        { __i + __n } -> __exactly<_It>;
        { __n + __i } -> __exactly<_It>;
        { __i - __n } -> __exactly<_It>;
        { __a - __a } -> __exactly<decltype(__n)>;
        __i[__n];
        static_cast<bool>(__a < __a);
    };
template <class _It> struct __deduced_category {
    using type = input_iterator_tag;
};
template <class _It>
    requires(!requires { typename _It::iterator_category; }) &&
            __reads_again<_It>
struct __deduced_category<_It> {
    using type = forward_iterator_tag;
};
template <class _It>
    requires(!requires { typename _It::iterator_category; }) &&
            __reads_back<_It>
struct __deduced_category<_It> {
    using type = bidirectional_iterator_tag;
};
template <class _It>
    requires(!requires { typename _It::iterator_category; }) &&
            __reads_anywhere<_It>
struct __deduced_category<_It> {
    using type = random_access_iterator_tag;
};
template <class _It>
    requires requires { typename _It::iterator_category; }
struct __deduced_category<_It> {
    using type = typename _It::iterator_category;
};
template <class _It> struct __arrow {
    using type = void;
};
template <class _It>
    requires(!requires { typename _It::pointer; }) &&
            requires(_It &__i) { __i.operator->(); }
struct __arrow<_It> {
    using type = decltype(declval<_It &>().operator->());
};
template <class _It>
    requires requires { typename _It::pointer; }
struct __arrow<_It> {
    using type = typename _It::pointer;
};
template <class _It>
    requires(!__four_types<_It>) && __reads<_It>
struct __iterator_types<_It, void> {
    using iterator_category = typename __deduced_category<_It>::type;
    using value_type = typename _It::value_type;
    using difference_type = typename _It::difference_type;
    using pointer = typename __arrow<_It>::type;
    using reference = __star<_It>;
};
template <class _It>
    requires(!__four_types<_It> && !__reads<_It>) && __steps<_It>
struct __iterator_types<_It, void> {
    using iterator_category = output_iterator_tag;
    using value_type = void;
    using difference_type = void;
    using pointer = void;
    using reference = void;
};
#endif
template <class _It> struct iterator_traits : __iterator_types<_It> {
#if __cplusplus >= 202002L
    using __primary = void; // (no specialization of a program's)
#endif
};
template <class _Tp> struct iterator_traits<_Tp *> {
    using iterator_category = random_access_iterator_tag;
#if __cplusplus >= 202002L
    using iterator_concept = contiguous_iterator_tag;
#endif
    using value_type = __remove_cv(_Tp);
    using difference_type = ptrdiff_t;
    using pointer = _Tp *;
    using reference = _Tp &;
};
template <class _It>
using __value_of = typename iterator_traits<_It>::value_type;
template <class _It>
using __difference_of = typename iterator_traits<_It>::difference_type;
template <class _It>
using __category_of = typename iterator_traits<_It>::iterator_category;

// what a container's constructor asks of a template argument, to be taken for an iterator ([sequence.reqmts]/69)
template <class _It, class = void> inline constexpr bool __is_iterator = false;
template <class _Tp> inline constexpr bool __is_iterator<_Tp *, void> = true;
template <class _It>
inline constexpr bool __is_iterator<
    _It, void_t<typename iterator_traits<_It>::iterator_category>> =
    __is_convertible(typename iterator_traits<_It>::iterator_category,
                     input_iterator_tag);
template <class _It> using __if_iterator = enable_if_t<__is_iterator<_It>, int>;
template <class _It>
inline constexpr bool __is_forward =
    __is_convertible(__category_of<_It>, forward_iterator_tag);
template <class _It>
inline constexpr bool __is_random_access =
    __is_convertible(__category_of<_It>, random_access_iterator_tag);

// [iterator.operations]
template <class _It, class _Distance>
constexpr void advance(_It &__i, _Distance __n)
{
    __difference_of<_It> __k = __n;
    if constexpr (__is_random_access<_It>) {
        __i += __k;
    } else {
        for (; __k > 0; --__k)
            ++__i;
        if constexpr (__is_convertible(__category_of<_It>,
                                       bidirectional_iterator_tag))
            for (; __k < 0; ++__k)
                --__i;
    }
}
template <class _It>
constexpr __difference_of<_It> distance(_It __first, _It __last)
{
    if constexpr (__is_random_access<_It>) {
        return __last - __first;
    } else {
        __difference_of<_It> __n = 0;
        for (; __first != __last; ++__first)
            ++__n;
        return __n;
    }
}
template <class _It>
[[nodiscard]] constexpr _It next(_It __i, __difference_of<_It> __n = 1)
{
    if constexpr (__is_random_access<_It>)
        __i += __n;
    else
        __v1::advance(__i, __n);
    return __i;
}
template <class _It>
[[nodiscard]] constexpr _It prev(_It __i, __difference_of<_It> __n = 1)
{
    if constexpr (__is_random_access<_It>)
        __i -= __n;
    else
        __v1::advance(__i, -__n);
    return __i;
}

// [reverse.iterators]
template <class _It> class reverse_iterator
{
  protected:
    _It current;

  public:
    using iterator_type = _It;
    using iterator_category = __category_of<_It>;
    using value_type = __value_of<_It>;
    using difference_type = __difference_of<_It>;
    using pointer = typename iterator_traits<_It>::pointer;
    using reference = typename iterator_traits<_It>::reference;

    constexpr reverse_iterator() : current()
    {
    }
    constexpr explicit reverse_iterator(_It __i)
        : current(static_cast<_It &&>(__i))
    {
    }
    template <class _Up, enable_if_t<!__is_same(_Up, _It) &&
                                         __is_convertible(const _Up &, _It),
                                     int> = 0>
    constexpr reverse_iterator(const reverse_iterator<_Up> &__u)
        : current(__u.base())
    {
    }
    template <class _Up, enable_if_t<!__is_same(_Up, _It) &&
                                         __is_assignable(_It &, const _Up &),
                                     int> = 0>
    constexpr reverse_iterator &operator=(const reverse_iterator<_Up> &__u)
    {
        current = __u.base();
        return *this;
    }
    constexpr _It base() const
    {
        return current;
    }
    constexpr reference operator*() const
    {
        _It __i = current;
        return *--__i;
    }
    constexpr pointer operator->() const
    {
        _It __i = current;
        --__i;
        if constexpr (__is_pointer(_It))
            return __i;
        else
            return __i.operator->();
    }
    constexpr reverse_iterator &operator++()
    {
        --current;
        return *this;
    }
    constexpr reverse_iterator operator++(int)
    {
        reverse_iterator __old = *this;
        --current;
        return __old;
    }
    constexpr reverse_iterator &operator--()
    {
        ++current;
        return *this;
    }
    constexpr reverse_iterator operator--(int)
    {
        reverse_iterator __old = *this;
        ++current;
        return __old;
    }
    constexpr reverse_iterator operator+(difference_type __n) const
    {
        return reverse_iterator(current - __n);
    }
    constexpr reverse_iterator operator-(difference_type __n) const
    {
        return reverse_iterator(current + __n);
    }
    constexpr reverse_iterator &operator+=(difference_type __n)
    {
        current -= __n;
        return *this;
    }
    constexpr reverse_iterator &operator-=(difference_type __n)
    {
        current += __n;
        return *this;
    }
    constexpr reference operator[](difference_type __n) const
    {
        return current[-__n - 1];
    }
};
template <class _Ap, class _Bp>
constexpr bool operator==(const reverse_iterator<_Ap> &__a,
                          const reverse_iterator<_Bp> &__b)
{
    return __a.base() == __b.base();
}
template <class _Ap, class _Bp>
constexpr bool operator!=(const reverse_iterator<_Ap> &__a,
                          const reverse_iterator<_Bp> &__b)
{
    return __a.base() != __b.base();
}
template <class _Ap, class _Bp>
constexpr bool operator<(const reverse_iterator<_Ap> &__a,
                         const reverse_iterator<_Bp> &__b)
{
    return __a.base() > __b.base();
}
template <class _Ap, class _Bp>
constexpr bool operator>(const reverse_iterator<_Ap> &__a,
                         const reverse_iterator<_Bp> &__b)
{
    return __a.base() < __b.base();
}
template <class _Ap, class _Bp>
constexpr bool operator<=(const reverse_iterator<_Ap> &__a,
                          const reverse_iterator<_Bp> &__b)
{
    return __a.base() >= __b.base();
}
template <class _Ap, class _Bp>
constexpr bool operator>=(const reverse_iterator<_Ap> &__a,
                          const reverse_iterator<_Bp> &__b)
{
    return __a.base() <= __b.base();
}
template <class _Ap, class _Bp>
constexpr auto operator-(const reverse_iterator<_Ap> &__a,
                         const reverse_iterator<_Bp> &__b)
    -> decltype(__b.base() - __a.base())
{
    return __b.base() - __a.base();
}
template <class _It>
constexpr reverse_iterator<_It> operator+(__difference_of<_It> __n,
                                          const reverse_iterator<_It> &__i)
{
    return __i + __n;
}
template <class _It>
constexpr reverse_iterator<_It> make_reverse_iterator(_It __i)
{
    return reverse_iterator<_It>(static_cast<_It &&>(__i));
}

// [move.iterators]
template <class _It> class move_iterator
{
    _It __at;
    using _Ref = typename iterator_traits<_It>::reference;

  public:
    using iterator_type = _It;
    using iterator_category = __category_of<_It>;
    using value_type = __value_of<_It>;
    using difference_type = __difference_of<_It>;
    using pointer = _It;
    using reference = conditional_t<__is_reference(_Ref),
                                    __remove_reference_t(_Ref) &&, _Ref>;

    constexpr move_iterator() : __at()
    {
    }
    constexpr explicit move_iterator(_It __i) : __at(static_cast<_It &&>(__i))
    {
    }
    template <class _Up, enable_if_t<!__is_same(_Up, _It) &&
                                         __is_convertible(const _Up &, _It),
                                     int> = 0>
    constexpr move_iterator(const move_iterator<_Up> &__u) : __at(__u.base())
    {
    }
    constexpr _It base() const
    {
        return __at;
    }
    constexpr reference operator*() const
    {
        return static_cast<reference>(*__at);
    }
    constexpr pointer operator->() const
    {
        return __at;
    }
    constexpr move_iterator &operator++()
    {
        ++__at;
        return *this;
    }
    constexpr move_iterator operator++(int)
    {
        return move_iterator(__at++);
    }
    constexpr move_iterator &operator--()
    {
        --__at;
        return *this;
    }
    constexpr move_iterator operator--(int)
    {
        return move_iterator(__at--);
    }
    constexpr move_iterator operator+(difference_type __n) const
    {
        return move_iterator(__at + __n);
    }
    constexpr move_iterator operator-(difference_type __n) const
    {
        return move_iterator(__at - __n);
    }
    constexpr move_iterator &operator+=(difference_type __n)
    {
        __at += __n;
        return *this;
    }
    constexpr move_iterator &operator-=(difference_type __n)
    {
        __at -= __n;
        return *this;
    }
    constexpr reference operator[](difference_type __n) const
    {
        return static_cast<reference>(__at[__n]);
    }
};
template <class _Ap, class _Bp>
constexpr bool operator==(const move_iterator<_Ap> &__a,
                          const move_iterator<_Bp> &__b)
{
    return __a.base() == __b.base();
}
template <class _Ap, class _Bp>
constexpr bool operator!=(const move_iterator<_Ap> &__a,
                          const move_iterator<_Bp> &__b)
{
    return !(__a.base() == __b.base());
}
template <class _Ap, class _Bp>
constexpr bool operator<(const move_iterator<_Ap> &__a,
                         const move_iterator<_Bp> &__b)
{
    return __a.base() < __b.base();
}
template <class _Ap, class _Bp>
constexpr bool operator>(const move_iterator<_Ap> &__a,
                         const move_iterator<_Bp> &__b)
{
    return __b.base() < __a.base();
}
template <class _Ap, class _Bp>
constexpr bool operator<=(const move_iterator<_Ap> &__a,
                          const move_iterator<_Bp> &__b)
{
    return !(__b.base() < __a.base());
}
template <class _Ap, class _Bp>
constexpr bool operator>=(const move_iterator<_Ap> &__a,
                          const move_iterator<_Bp> &__b)
{
    return !(__a.base() < __b.base());
}
template <class _Ap, class _Bp>
constexpr auto operator-(const move_iterator<_Ap> &__a,
                         const move_iterator<_Bp> &__b)
    -> decltype(__a.base() - __b.base())
{
    return __a.base() - __b.base();
}
template <class _It>
constexpr move_iterator<_It> operator+(__difference_of<_It> __n,
                                       const move_iterator<_It> &__i)
{
    return __i + __n;
}
template <class _It> constexpr move_iterator<_It> make_move_iterator(_It __i)
{
    return move_iterator<_It>(static_cast<_It &&>(__i));
}

// [insert.iterators]
struct __output_types {
    using iterator_category = output_iterator_tag;
    using value_type = void;
#if __cplusplus >= 202002L
    using difference_type = ptrdiff_t;
#else
    using difference_type = void;
#endif
    using pointer = void;
    using reference = void;
};
#define _VXX_INSERTER(__name, __call)                                          \
    template <class _Container> class __name : public __output_types           \
    {                                                                          \
      protected:                                                               \
        _Container *container;                                                 \
                                                                               \
      public:                                                                  \
        using container_type = _Container;                                     \
        _VXX_CONSTEXPR20 explicit __name(_Container &__c)                      \
            : container(__builtin_addressof(__c))                              \
        {                                                                      \
        }                                                                      \
        _VXX_CONSTEXPR20 __name &                                              \
        operator=(const typename _Container::value_type &__v)                  \
        {                                                                      \
            container->__call(__v);                                            \
            return *this;                                                      \
        }                                                                      \
        _VXX_CONSTEXPR20 __name &                                              \
        operator=(typename _Container::value_type &&__v)                       \
        {                                                                      \
            container->__call(                                                 \
                static_cast<typename _Container::value_type &&>(__v));         \
            return *this;                                                      \
        }                                                                      \
        _VXX_CONSTEXPR20 __name &operator*()                                   \
        {                                                                      \
            return *this;                                                      \
        }                                                                      \
        _VXX_CONSTEXPR20 __name &operator++()                                  \
        {                                                                      \
            return *this;                                                      \
        }                                                                      \
        _VXX_CONSTEXPR20 __name operator++(int)                                \
        {                                                                      \
            return *this;                                                      \
        }                                                                      \
    };
_VXX_INSERTER(back_insert_iterator, push_back)
_VXX_INSERTER(front_insert_iterator, push_front)
#undef _VXX_INSERTER
template <class _Container>
_VXX_CONSTEXPR20 back_insert_iterator<_Container> back_inserter(_Container &__c)
{
    return back_insert_iterator<_Container>(__c);
}
template <class _Container>
_VXX_CONSTEXPR20 front_insert_iterator<_Container>
front_inserter(_Container &__c)
{
    return front_insert_iterator<_Container>(__c);
}
template <class _Container> class insert_iterator : public __output_types
{
  protected:
    _Container *container;
    typename _Container::iterator iter;

  public:
    using container_type = _Container;
    _VXX_CONSTEXPR20 insert_iterator(_Container &__c,
                                     typename _Container::iterator __i)
        : container(__builtin_addressof(__c)), iter(__i)
    {
    }
    _VXX_CONSTEXPR20 insert_iterator &
    operator=(const typename _Container::value_type &__v)
    {
        iter = container->insert(iter, __v);
        ++iter;
        return *this;
    }
    _VXX_CONSTEXPR20 insert_iterator &
    operator=(typename _Container::value_type &&__v)
    {
        iter = container->insert(
            iter, static_cast<typename _Container::value_type &&>(__v));
        ++iter;
        return *this;
    }
    _VXX_CONSTEXPR20 insert_iterator &operator*()
    {
        return *this;
    }
    _VXX_CONSTEXPR20 insert_iterator &operator++()
    {
        return *this;
    }
    _VXX_CONSTEXPR20 insert_iterator &operator++(int)
    {
        return *this;
    }
};
template <class _Container>
_VXX_CONSTEXPR20 insert_iterator<_Container>
inserter(_Container &__c, typename _Container::iterator __i)
{
    return insert_iterator<_Container>(__c, __i);
}

// [iterator.range]
template <class _Cp> constexpr auto begin(_Cp &__c) -> decltype(__c.begin())
{
    return __c.begin();
}
template <class _Cp>
constexpr auto begin(const _Cp &__c) -> decltype(__c.begin())
{
    return __c.begin();
}
template <class _Cp> constexpr auto end(_Cp &__c) -> decltype(__c.end())
{
    return __c.end();
}
template <class _Cp> constexpr auto end(const _Cp &__c) -> decltype(__c.end())
{
    return __c.end();
}
template <class _Tp, size_t __n> constexpr _Tp *begin(_Tp (&__a)[__n]) noexcept
{
    return __a;
}
template <class _Tp, size_t __n> constexpr _Tp *end(_Tp (&__a)[__n]) noexcept
{
    return __a + __n;
}
template <class _Cp>
constexpr auto cbegin(const _Cp &__c) noexcept(noexcept(__v1::begin(__c)))
    -> decltype(__v1::begin(__c))
{
    return __v1::begin(__c);
}
template <class _Cp>
constexpr auto cend(const _Cp &__c) noexcept(noexcept(__v1::end(__c)))
    -> decltype(__v1::end(__c))
{
    return __v1::end(__c);
}
template <class _Cp> constexpr auto rbegin(_Cp &__c) -> decltype(__c.rbegin())
{
    return __c.rbegin();
}
template <class _Cp>
constexpr auto rbegin(const _Cp &__c) -> decltype(__c.rbegin())
{
    return __c.rbegin();
}
template <class _Cp> constexpr auto rend(_Cp &__c) -> decltype(__c.rend())
{
    return __c.rend();
}
template <class _Cp> constexpr auto rend(const _Cp &__c) -> decltype(__c.rend())
{
    return __c.rend();
}
template <class _Tp, size_t __n>
constexpr reverse_iterator<_Tp *> rbegin(_Tp (&__a)[__n])
{
    return reverse_iterator<_Tp *>(__a + __n);
}
template <class _Tp, size_t __n>
constexpr reverse_iterator<_Tp *> rend(_Tp (&__a)[__n])
{
    return reverse_iterator<_Tp *>(__a);
}
template <class _Ep>
constexpr reverse_iterator<const _Ep *> rbegin(initializer_list<_Ep> __l)
{
    return reverse_iterator<const _Ep *>(__l.end());
}
template <class _Ep>
constexpr reverse_iterator<const _Ep *> rend(initializer_list<_Ep> __l)
{
    return reverse_iterator<const _Ep *>(__l.begin());
}
template <class _Cp> constexpr auto crbegin(const _Cp &__c)
{
    return __v1::rbegin(__c);
}
template <class _Cp> constexpr auto crend(const _Cp &__c)
{
    return __v1::rend(__c);
}
template <class _Cp> constexpr auto size(const _Cp &__c) -> decltype(__c.size())
{
    return __c.size();
}
template <class _Tp, size_t __n>
constexpr size_t size(const _Tp (&)[__n]) noexcept
{
    return __n;
}
#if __cplusplus >= 202002L
template <class _Cp>
constexpr auto ssize(const _Cp &__c)
    -> common_type_t<ptrdiff_t, __make_signed(decltype(__c.size()))>
{
    return static_cast<
        common_type_t<ptrdiff_t, __make_signed(decltype(__c.size()))>>(
        __c.size());
}
template <class _Tp, ptrdiff_t __n>
constexpr ptrdiff_t ssize(const _Tp (&)[__n]) noexcept
{
    return __n;
}
#endif
template <class _Cp>
[[nodiscard]] constexpr auto empty(const _Cp &__c) -> decltype(__c.empty())
{
    return __c.empty();
}
template <class _Tp, size_t __n>
[[nodiscard]] constexpr bool empty(const _Tp (&)[__n]) noexcept
{
    return false;
}
template <class _Ep>
[[nodiscard]] constexpr bool empty(initializer_list<_Ep> __l) noexcept
{
    return !__l.size();
}
template <class _Cp> constexpr auto data(_Cp &__c) -> decltype(__c.data())
{
    return __c.data();
}
template <class _Cp> constexpr auto data(const _Cp &__c) -> decltype(__c.data())
{
    return __c.data();
}
template <class _Tp, size_t __n> constexpr _Tp *data(_Tp (&__a)[__n]) noexcept
{
    return __a;
}
template <class _Ep>
constexpr const _Ep *data(initializer_list<_Ep> __l) noexcept
{
    return __l.begin();
}

// [pointer.conversion]: the address, in every edition
template <class _Tp> constexpr _Tp *__to_address(_Tp *__p) noexcept
{
    return __p;
}
template <class _Ptr> constexpr auto __to_address(const _Ptr &__p) noexcept
{
    return __v1::__to_address(__p.operator->());
}

} // namespace __v1
} // namespace std
