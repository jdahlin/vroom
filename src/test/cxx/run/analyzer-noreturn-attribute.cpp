/* clang's analyzer_noreturn, which __has_feature(attribute_analyzer_noreturn)
   announces, on a function that does return (SDL_assert.h). */
extern "C" void report() __attribute__((analyzer_noreturn));
extern "C" void report() {}

int main()
{
    report();
    return 0;
}
