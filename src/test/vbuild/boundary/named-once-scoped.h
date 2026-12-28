#ifndef NAMED_ONCE_SCOPED_H
#define NAMED_ONCE_SCOPED_H
namespace n
{
#ifndef once_type_defined
typedef int once_type;
#define once_type_defined
#endif
} // namespace n
#endif
