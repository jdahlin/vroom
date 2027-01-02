// The streams of <sstream>.
#include <sstream>
#include <__v/string_streams.h>

namespace std
{
inline namespace __v1
{

#define STREAMS(Ch)                                                            \
    template class basic_stringbuf<Ch>;                                        \
    template class basic_istringstream<Ch>;                                    \
    template class basic_ostringstream<Ch>;                                    \
    template class basic_stringstream<Ch>;
STREAMS(char)
STREAMS(wchar_t)

} // namespace __v1
} // namespace std
