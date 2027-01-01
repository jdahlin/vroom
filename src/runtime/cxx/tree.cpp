// The red-black tree of map and set [associative]: its links and its balance.
//
// No red node has a red child, and every way down has as many black nodes.  The head is above the root, and only its
// left link is there.
#include <map>

namespace std
{
inline namespace __v1
{

__tree_node *__tree_prev(__tree_node *n) noexcept
{
    if (n->__left) {
        n = n->__left;
        while (n->__right)
            n = n->__right;
        return n;
    }
    while (n->__up->__left == n)
        n = n->__up;
    return n->__up;
}

// `to` takes the place of `from` under its parent
static void replace(__tree_node *from, __tree_node *to)
{
    __tree_node *up = from->__up;
    if (up->__left == from)
        up->__left = to;
    else
        up->__right = to;
    if (to)
        to->__up = up;
}
static void turn_left(__tree_node *n)
{
    __tree_node *right = n->__right;
    n->__right = right->__left;
    if (right->__left)
        right->__left->__up = n;
    replace(n, right);
    right->__left = n;
    n->__up = right;
}
static void turn_right(__tree_node *n)
{
    __tree_node *left = n->__left;
    n->__left = left->__right;
    if (left->__right)
        left->__right->__up = n;
    replace(n, left);
    left->__right = n;
    n->__up = left;
}

void __tree_head::__insert(__tree_node *n, __tree_place place) noexcept
{
    n->__left = n->__right = nullptr;
    n->__up = place.__parent;
    n->__red = true;
    if (place.__on_left) {
        place.__parent->__left = n;
        if (place.__parent == __first)
            __first = n;
    } else {
        place.__parent->__right = n;
    }
    ++__n;
    while (n != __left && n->__up->__red) {
        // (a red parent is not the root, so there is one above it)
        __tree_node *up = n->__up;
        __tree_node *top = up->__up;
        const bool on_left = top->__left == up;
        __tree_node *other = on_left ? top->__right : top->__left;
        if (other && other->__red) {
            up->__red = other->__red = false;
            top->__red = true;
            n = top;
            continue;
        }
        if (on_left) {
            if (up->__right == n) {
                turn_left(up);
                up = n;
            }
            turn_right(top);
        } else {
            if (up->__left == n) {
                turn_right(up);
                up = n;
            }
            turn_left(top);
        }
        up->__red = false;
        top->__red = true;
        break;
    }
    __left->__red = false;
}

__tree_node *__tree_head::__remove(__tree_node *n) noexcept
{
    __tree_node *next = __tree_next(n);
    if (__first == n)
        __first = next;
    --__n;
    // `child`, which may be none, goes where a node leaves, under `up`
    __tree_node *child, *up;
    bool red = n->__red;
    if (!n->__left || !n->__right) {
        child = n->__left ? n->__left : n->__right;
        up = n->__up;
        replace(n, child);
    } else {
        // the next one, which has no left child, leaves its place and takes n's
        red = next->__red;
        child = next->__right;
        if (next->__up == n) {
            up = next;
        } else {
            up = next->__up;
            replace(next, child);
            next->__right = n->__right;
            next->__right->__up = next;
        }
        replace(n, next);
        next->__left = n->__left;
        next->__left->__up = next;
        next->__red = n->__red;
    }
    if (red)
        return next;
    // the ways through child have one black node too few
    while (child != __left && !(child && child->__red)) {
        const bool on_left = up->__left == child;
        __tree_node *other = on_left ? up->__right : up->__left;
        if (other->__red) {
            other->__red = false;
            up->__red = true;
            if (on_left)
                turn_left(up);
            else
                turn_right(up);
            other = on_left ? up->__right : up->__left;
        }
        __tree_node *near = on_left ? other->__left : other->__right;
        __tree_node *far = on_left ? other->__right : other->__left;
        if (!(near && near->__red) && !(far && far->__red)) {
            other->__red = true;
            child = up;
            up = up->__up;
            continue;
        }
        if (!(far && far->__red)) {
            near->__red = false;
            other->__red = true;
            if (on_left)
                turn_right(other);
            else
                turn_left(other);
            far = other;
            other = near;
        }
        other->__red = up->__red;
        up->__red = false;
        far->__red = false;
        if (on_left)
            turn_left(up);
        else
            turn_right(up);
        return next;
    }
    if (child)
        child->__red = false;
    return next;
}

void __tree_head::__take(__tree_head &from) noexcept
{
    if (!from.__n)
        return;
    __left = from.__left;
    __first = from.__first;
    __n = from.__n;
    __left->__up = __end();
    from.__clear();
}

static void free_nodes(__tree_node *n) noexcept
{
    while (n) {
        free_nodes(n->__right);
        __tree_node *left = n->__left;
        ::operator delete(static_cast<void *>(n));
        n = left;
    }
}
void __tree_head::__free() noexcept
{
    free_nodes(__left);
}

} // namespace __v1
} // namespace std
