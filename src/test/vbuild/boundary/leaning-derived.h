#ifndef LEANING_DERIVED_H
#define LEANING_DERIVED_H
struct Drawn;
namespace other
{
struct Root {
};
template <typename T> int seen(T *);
} // namespace other
int seen(const void *);
int hidden(const void *);
#endif
