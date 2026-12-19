// MANGLE: _Z4callI12has_co_awaitQrQT__XcldtfL0p_onawEEEvS1_
// A requires-clause that calls x.operator co_await() is part of the function's
// name (the expression `dt <expression> on aw`, [abi:mangling-operator]).
struct awaiter {
};
struct has_co_await {
    awaiter operator co_await();
};
template <class T>
    requires requires(T t) { t.operator co_await(); }
void call(T);
void use()
{
    call(has_co_await());
}
