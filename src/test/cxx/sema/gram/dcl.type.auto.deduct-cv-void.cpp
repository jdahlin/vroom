// cv auto deduces cv void from a return with no value.
const auto a()
{
    return void();
}
const auto b()
{
    return;
}
static_assert(__is_same(decltype(a), const void()), "");
static_assert(__is_same(decltype(b), const void()), "");
