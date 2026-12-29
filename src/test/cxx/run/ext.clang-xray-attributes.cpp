// [ext:clang_attributes]: xray_always_instrument, xray_never_instrument and xray_log_args are hints to an
// instrumentation vcc does not have (compiler-rt marks its functions with them)
#define NEVER __attribute__((xray_never_instrument))
struct Guard {
    Guard(int *at, unsigned long size) NEVER : at(at), size(size) {}
    ~Guard() NEVER;
    unsigned long bytes() const NEVER { return size; }
    int *at;
    unsigned long size;
};
Guard::~Guard() NEVER { *at = 0; }
[[clang::xray_never_instrument]] int two() { return 2; }
__attribute__((xray_always_instrument)) int three() { return 3; }
[[clang::xray_always_instrument, clang::xray_log_args(1)]] int same(int x) { return x; }

int main()
{
    int cell = 4;
    unsigned long bytes = 0;
    {
        Guard guard(&cell, 5);
        bytes = guard.bytes();
    }
    return cell == 0 && bytes == 5 && two() + three() == same(5) ? 0 : 1;
}
