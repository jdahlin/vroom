/* [msvc.name]: an unnamed namespace is named by a hash of the main file's
 * path, so that two files' members have different names.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O0
 * FLAGS: -std=c++20 -fno-exceptions
 * MATCH: "?use@@YAHXZ": \tcallq\t"\?hidden@\?A0x[0-9A-F]{1,8}@@YAHPEAUInner@1@@Z"\n
 */
namespace
{
struct Inner {
    int m;
};
[[gnu::noinline]] int hidden(Inner *i)
{
    return i->m;
}
} // namespace

int use()
{
    Inner i{3};
    return hidden(&i);
}
