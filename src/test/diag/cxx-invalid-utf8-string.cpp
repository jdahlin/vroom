//% flags -std=c++20
// a literal has one message, however many of its bytes are not UTF-8
const char *several = "aÿbÿÿc";
const char *raw = R"(ÿ ÿ)";
const char *joined = "ÿ" "ok" "ÿÿ";
const wchar_t *wide = L"ÿÿ";
const char8_t *raw_wide = u8R"(ÿ ÿ)";
static_assert(sizeof("ÿÿ") == 3);
