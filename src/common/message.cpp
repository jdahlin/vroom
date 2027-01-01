/* message.cpp: a message's text made of a format (common/message.h). */
#include "common/message.h"

#include <array>
#include <stdio.h>
#include <stdlib.h>

namespace common
{

void message_give(const MessageSink &sink, Message message, const char *format,
                  va_list arguments)
{
    std::array<char, 1024> small;
    va_list again{};
    va_copy(again, arguments);
    const int wanted = vsnprintf(small.data(), small.size(), format, arguments);
    auto length = static_cast<size_t>(wanted < 0 ? 0 : wanted);
    char *large = nullptr;
    if (length >= small.size()) {
        /* (cut short when there is no memory: a message is no reason to fail) */
        large = static_cast<char *>(malloc(length + 1));
        if (large)
            vsnprintf(large, length + 1, format, again);
        else
            length = small.size() - 1;
    }
    va_end(again);
    message.text = {large ? large : small.data(), length};
    sink.take(sink.context, message);
    free(large);
}

} // namespace common
