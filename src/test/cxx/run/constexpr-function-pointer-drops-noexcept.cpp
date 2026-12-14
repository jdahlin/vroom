/* [conv.fctptr]/1: a constexpr pointer to a noexcept function, read as a
   pointer to function in a constant initializer (libc++abi's
   default_terminate_handler = std::abort) */
int calls = 0;
void hit() noexcept { calls++; }
typedef void (*Handler)();
static constexpr Handler fallback = hit;
constinit Handler current = fallback;

int main()
{
    current();
    if (calls != 1)
        return 1;
    return 0;
}
