// Nodes of <list> and <forward_list> that are nothing but storage.
#include <list>

namespace std
{
inline namespace __v1
{

void __free_list(__list_links *head) noexcept
{
    for (__list_links *n = head->__next; n != head;) {
        __list_links *next = n->__next;
        ::operator delete(static_cast<void *>(n));
        n = next;
    }
}
void __free_chain(__chain_link *n) noexcept
{
    while (n) {
        __chain_link *next = n->__next;
        ::operator delete(static_cast<void *>(n));
        n = next;
    }
}

} // namespace __v1
} // namespace std
