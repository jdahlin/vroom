#ifndef LEANING_DERIVED_H
#define LEANING_DERIVED_H
struct Drawn;
struct Turned;
struct Crate;
template <typename T> struct Boxed {
};
namespace other
{
struct Root {
};
template <typename T> int seen(T *);
} // namespace other
int seen(const void *);
int hidden(const void *);
#endif
