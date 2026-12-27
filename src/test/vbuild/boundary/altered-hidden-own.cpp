// missed: it may not name the private type, though the class in the header it does not include may
#include "altered-hidden.h"
template <class T> typename T::Hidden named(T *)
{
    return 1;
}
long named(...)
{
    return 2;
}
int size_of_named(HasHidden *of)
{
    return sizeof(named(of));
}
