//% flags -pedantic -std=c++20
// one warning for bytes in a row: ÿş then ÿ
/* a sequence cut short â‚
   ÿ on the next line */
int Ã¥; // Ã¥ is UTF-8
/* a surrogate í € */ // too large ô€€ overlong À€
#define BODY 1 // ÿ in a directive
#if 0          // ÿ in the directive that skips
// ÿ skipped
#elif 1 // ÿ taken
// ÿ in the group
#else // ÿ of the directive that skips
/* ÿ */
#endif // ÿ after it
#pragma clang diagnostic ignored "-Winvalid-utf8"
// ÿ quiet
#pragma clang diagnostic error "-Winvalid-utf8"
int x; // ÿ an error
