// a function of <cstdio> that takes a va_list, in a template, with the header behind it (perfetto)
// refused 'vsnprintf' is declared in <cstdio>, which is not included [-Wmissing-include]
#include <stdarg.h>
#include <string>

template <int n> struct Text {
    char text[n];
    Text(const char *format, ...)
    {
        va_list arguments;
        va_start(arguments, format);
        vsnprintf(text, sizeof(text), format, arguments);
        va_end(arguments);
    }
};
#include <stdio.h>

int main()
{
    return std::string(Text<10>("%d", 31).text) == "31" ? 0 : 1;
}
