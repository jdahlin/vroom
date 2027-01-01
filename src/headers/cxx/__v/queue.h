// <queue> and <stack> [queue.syn], [stack.syn].
#pragma once
#include <__v/algorithm.h>
#include <__v/deque.h>
#include <__v/vector.h>

namespace std
{
inline namespace __v1
{

template <class _Cp, class _Al>
using __if_takes = enable_if_t<__is_constructible(_Cp, const _Al &), int>;

// what a queue and a stack do with their container, but for the element that is next
#define _VXX_ADAPTOR(__name)                                                   \
  protected:                                                                   \
    _Cp c;                                                                     \
                                                                               \
  public:                                                                      \
    static_assert(__is_same(_Tp, typename _Cp::value_type),                    \
                  "the container is for another type");                        \
    using value_type = typename _Cp::value_type;                               \
    using reference = typename _Cp::reference;                                 \
    using const_reference = typename _Cp::const_reference;                     \
    using size_type = typename _Cp::size_type;                                 \
    using container_type = _Cp;                                                \
    __name() : c()                                                             \
    {                                                                          \
    }                                                                          \
    explicit __name(const _Cp &__c) : c(__c)                                   \
    {                                                                          \
    }                                                                          \
    explicit __name(_Cp &&__c) : c(static_cast<_Cp &&>(__c))                   \
    {                                                                          \
    }                                                                          \
    template <class _Al, __if_takes<_Cp, _Al> = 0>                             \
    explicit __name(const _Al &__a) : c(__a)                                   \
    {                                                                          \
    }                                                                          \
    template <class _Al, __if_takes<_Cp, _Al> = 0>                             \
    __name(const _Cp &__c, const _Al &__a) : c(__c, __a)                       \
    {                                                                          \
    }                                                                          \
    template <class _Al, __if_takes<_Cp, _Al> = 0>                             \
    __name(_Cp &&__c, const _Al &__a) : c(static_cast<_Cp &&>(__c), __a)       \
    {                                                                          \
    }                                                                          \
    template <class _Al, __if_takes<_Cp, _Al> = 0>                             \
    __name(const __name &__x, const _Al &__a) : c(__x.c, __a)                  \
    {                                                                          \
    }                                                                          \
    template <class _Al, __if_takes<_Cp, _Al> = 0>                             \
    __name(__name &&__x, const _Al &__a) : c(static_cast<_Cp &&>(__x.c), __a)  \
    {                                                                          \
    }                                                                          \
    [[nodiscard]] bool empty() const                                           \
    {                                                                          \
        return c.empty();                                                      \
    }                                                                          \
    size_type size() const                                                     \
    {                                                                          \
        return c.size();                                                       \
    }                                                                          \
    void push(const value_type &__v)                                           \
    {                                                                          \
        c.push_back(__v);                                                      \
    }                                                                          \
    void push(value_type &&__v)                                                \
    {                                                                          \
        c.push_back(static_cast<value_type &&>(__v));                          \
    }                                                                          \
    template <class... _Args> decltype(auto) emplace(_Args &&...__args)        \
    {                                                                          \
        return c.emplace_back(static_cast<_Args &&>(__args)...);               \
    }                                                                          \
    void swap(__name &__x) noexcept(is_nothrow_swappable_v<_Cp>)               \
    {                                                                          \
        using __v1::swap;                                                      \
        swap(c, __x.c);                                                        \
    }                                                                          \
    friend void swap(__name &__x,                                              \
                     __name &__y) noexcept(noexcept(__x.swap(__y)))            \
    {                                                                          \
        __x.swap(__y);                                                         \
    }                                                                          \
    friend bool operator==(const __name &__x, const __name &__y)               \
    {                                                                          \
        return __x.c == __y.c;                                                 \
    }                                                                          \
    friend bool operator!=(const __name &__x, const __name &__y)               \
    {                                                                          \
        return __x.c != __y.c;                                                 \
    }                                                                          \
    friend bool operator<(const __name &__x, const __name &__y)                \
    {                                                                          \
        return __x.c < __y.c;                                                  \
    }                                                                          \
    friend bool operator>(const __name &__x, const __name &__y)                \
    {                                                                          \
        return __x.c > __y.c;                                                  \
    }                                                                          \
    friend bool operator<=(const __name &__x, const __name &__y)               \
    {                                                                          \
        return __x.c <= __y.c;                                                 \
    }                                                                          \
    friend bool operator>=(const __name &__x, const __name &__y)               \
    {                                                                          \
        return __x.c >= __y.c;                                                 \
    }

template <class _Tp, class _Cp = deque<_Tp>> class queue
{
    _VXX_ADAPTOR(queue)
    reference front()
    {
        return c.front();
    }
    const_reference front() const
    {
        return c.front();
    }
    reference back()
    {
        return c.back();
    }
    const_reference back() const
    {
        return c.back();
    }
    void pop()
    {
        c.pop_front();
    }
};
template <class _Tp, class _Cp = deque<_Tp>> class stack
{
    _VXX_ADAPTOR(stack)
    reference top()
    {
        return c.back();
    }
    const_reference top() const
    {
        return c.back();
    }
    void pop()
    {
        c.pop_back();
    }
};
#undef _VXX_ADAPTOR
template <class _Cp> queue(_Cp) -> queue<typename _Cp::value_type, _Cp>;
template <class _Cp, class _Al>
queue(_Cp, _Al) -> queue<typename _Cp::value_type, _Cp>;
template <class _Cp> stack(_Cp) -> stack<typename _Cp::value_type, _Cp>;
template <class _Cp, class _Al>
stack(_Cp, _Al) -> stack<typename _Cp::value_type, _Cp>;

// [priority.queue]
template <class _Tp, class _Cp = vector<_Tp>,
          class _Cmp = less<typename _Cp::value_type>>
class priority_queue
{
  protected:
    _Cp c;
    _Cmp comp;

  public:
    static_assert(__is_same(_Tp, typename _Cp::value_type),
                  "the container is for another type");
    using value_type = typename _Cp::value_type;
    using reference = typename _Cp::reference;
    using const_reference = typename _Cp::const_reference;
    using size_type = typename _Cp::size_type;
    using container_type = _Cp;
    using value_compare = _Cmp;

    priority_queue() : c(), comp()
    {
    }
    explicit priority_queue(const _Cmp &__cmp) : c(), comp(__cmp)
    {
    }
    priority_queue(const _Cmp &__cmp, const _Cp &__c) : c(__c), comp(__cmp)
    {
        __v1::make_heap(c.begin(), c.end(), comp);
    }
    priority_queue(const _Cmp &__cmp, _Cp &&__c)
        : c(static_cast<_Cp &&>(__c)), comp(__cmp)
    {
        __v1::make_heap(c.begin(), c.end(), comp);
    }
    template <class _It, __if_iterator<_It> = 0>
    priority_queue(_It __f, _It __l, const _Cmp &__cmp = _Cmp())
        : c(__f, __l), comp(__cmp)
    {
        __v1::make_heap(c.begin(), c.end(), comp);
    }
    template <class _It, __if_iterator<_It> = 0>
    priority_queue(_It __f, _It __l, const _Cmp &__cmp, const _Cp &__c)
        : c(__c), comp(__cmp)
    {
        c.insert(c.end(), __f, __l);
        __v1::make_heap(c.begin(), c.end(), comp);
    }
    template <class _It, __if_iterator<_It> = 0>
    priority_queue(_It __f, _It __l, const _Cmp &__cmp, _Cp &&__c)
        : c(static_cast<_Cp &&>(__c)), comp(__cmp)
    {
        c.insert(c.end(), __f, __l);
        __v1::make_heap(c.begin(), c.end(), comp);
    }
    template <class _Al, __if_takes<_Cp, _Al> = 0>
    explicit priority_queue(const _Al &__a) : c(__a), comp()
    {
    }
    template <class _Al, __if_takes<_Cp, _Al> = 0>
    priority_queue(const _Cmp &__cmp, const _Al &__a) : c(__a), comp(__cmp)
    {
    }
    template <class _Al, __if_takes<_Cp, _Al> = 0>
    priority_queue(const priority_queue &__x, const _Al &__a)
        : c(__x.c, __a), comp(__x.comp)
    {
    }
    template <class _Al, __if_takes<_Cp, _Al> = 0>
    priority_queue(priority_queue &&__x, const _Al &__a)
        : c(static_cast<_Cp &&>(__x.c), __a), comp(__x.comp)
    {
    }
    [[nodiscard]] bool empty() const
    {
        return c.empty();
    }
    size_type size() const
    {
        return c.size();
    }
    const_reference top() const
    {
        return c.front();
    }
    void push(const value_type &__v)
    {
        c.push_back(__v);
        __v1::push_heap(c.begin(), c.end(), comp);
    }
    void push(value_type &&__v)
    {
        c.push_back(static_cast<value_type &&>(__v));
        __v1::push_heap(c.begin(), c.end(), comp);
    }
    template <class... _Args> void emplace(_Args &&...__args)
    {
        c.emplace_back(static_cast<_Args &&>(__args)...);
        __v1::push_heap(c.begin(), c.end(), comp);
    }
    void pop()
    {
        __v1::pop_heap(c.begin(), c.end(), comp);
        c.pop_back();
    }
    void swap(priority_queue &__x) noexcept(is_nothrow_swappable_v<_Cp> &&
                                            is_nothrow_swappable_v<_Cmp>)
    {
        using __v1::swap;
        swap(c, __x.c);
        swap(comp, __x.comp);
    }
    friend void swap(priority_queue &__x,
                     priority_queue &__y) noexcept(noexcept(__x.swap(__y)))
    {
        __x.swap(__y);
    }
};
template <class _Cmp, class _Cp>
priority_queue(_Cmp, _Cp)
    -> priority_queue<typename _Cp::value_type, _Cp, _Cmp>;
template <class _It, class _Cmp = less<__value_of<_It>>,
          class _Cp = vector<__value_of<_It>>, __if_iterator<_It> = 0>
priority_queue(_It, _It, _Cmp = _Cmp(), _Cp = _Cp())
    -> priority_queue<__value_of<_It>, _Cp, _Cmp>;

} // namespace __v1
} // namespace std
