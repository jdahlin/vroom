/* diag-vxx-flags: --target=x86_64-linux-gnu -std=c++20 */
/* [ext:clang_address_space] the last one: 14, where no pointer is __ptr32 */
int __attribute__((address_space(14))) *last;
static_assert(sizeof(last) == 8);
int read()
{
    return *last;
}
int __attribute__((address_space(15))) *too_large;
