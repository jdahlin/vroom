// [impl.clang]: what Microsoft's run-time library calls is undecorated in the
// global namespace, and an ordinary function elsewhere
int wmain(int, wchar_t **) { return 0; }
int WinMain(void *, void *, char *, int) { return 0; }
int wWinMain(void *, void *, wchar_t *, int) { return 0; }
int DllMain(void *, unsigned long, void *) { return 1; }
namespace n
{
int wmain() { return 0; }
int main(int) { return 0; }
} // namespace n
struct S {
    static int DllMain();
};
int S::DllMain() { return 0; }
// MANGLE: wmain
// MANGLE: WinMain
// MANGLE: wWinMain
// MANGLE: DllMain
// MANGLE: ?wmain@n@@YAHXZ
// MANGLE: ?main@n@@YAHH@Z
// MANGLE: ?DllMain@S@@SAHXZ
