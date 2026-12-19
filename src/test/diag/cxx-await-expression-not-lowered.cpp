/* diag-flags: -x c++ -std=c++20 -c -o /dev/null */
/* diag-differs: vcc has no coroutine lowering yet: the function with a co_await is refused, not compiled as if it never suspended */
struct aw {
    bool await_ready() const noexcept { return false; }
    void await_suspend(int) const noexcept {}
    int await_resume() const noexcept { return 3; }
};
struct aw2 { aw operator co_await() const { return {}; } };
void f()
{
    int a = co_await aw();
    int b = co_await aw2();
    (void)a; (void)b;
}
