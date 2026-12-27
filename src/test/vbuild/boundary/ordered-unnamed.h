#ifndef ORDERED_UNNAMED_H
#define ORDERED_UNNAMED_H
namespace
{
struct Unseen {
};
} // namespace
inline int unseen_lambda()
{
    return [](auto i) { return i; }(1);
}
#endif
