// [ext:gnu_conditional_omitted], [ext:gnu_attributes]:
// A weak variable's address may be null: not a constant condition.
__attribute__((weak)) extern int weak_int;
int strong_int;
constexpr bool weak_condition(bool) {
    int *p = &weak_int ?: &strong_int;
    return true;
}
static_assert(weak_condition(true)); // expected-error {{constant expression}}
