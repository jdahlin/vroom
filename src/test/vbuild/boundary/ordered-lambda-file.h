#ifndef ORDERED_LAMBDA_FILE_H
#define ORDERED_LAMBDA_FILE_H
template <typename F> __attribute__((noinline)) int called_in_file(F f)
{
    return f(1);
}
static int in_file()
{
    return called_in_file([](int i) { return i + 1; }) +
           [](auto i) { return i; }(2);
}
#endif
