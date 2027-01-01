/* binary-test.cpp: VIR's binary form (vir/binary.cpp) */
#include <array>
#include <stdio.h>
#include <string.h>
#include <string_view>

#include "common/buffer.h"
#include "common/hash.h"
#include "binary-test.h"
#include "virtest.h"
#include "vir/vir.h"

namespace virtest
{

/* u written in the binary form and read back in its place; null, or what went wrong */
const char *binary_round_trip(vir::Unit *u)
{
    common::Buffer first{}, second{};
    vir::unit_write(&first, u);
    vir::unit_free(u);
    vir::unit_init(u);
    const char *wrong = vir::unit_read(u, first.p, first.n);
    if (!wrong) {
        vir::unit_write(&second, u);
        if (first.n != second.n || memcmp(first.p, second.p, first.n) != 0)
            wrong = "written again it is another";
    }
    common::buffer_release(&first);
    common::buffer_release(&second);
    return wrong;
}

/* what is no unit is refused: cut off anywhere, any byte changed, more behind it, and lengths that are wrong
   under a right hash; how many were not */
int binary_selftest()
{
    static constexpr std::string_view text =
        "vir 1\n"
        "target x86_64-linux\n"
        "data @d align 8 = { i32 5, zero 8, bytes \"ab\", ptr @d+4 }\n"
        "sig %s = (int) -> int\n"
        "func @f %s {\n"
        "b0:\n  v0:i64 = param 0.0\n  v1:i64 = add v0, 9\n  ret v1\n}\n";
    /* the header's size and hash (vir/binary.cpp) */
    constexpr size_t HEADER = 32, HASH = 24;
    vir::Unit unit{};
    vir::ParseError error{};
    int bad = 0;

    vir::unit_init(&unit);
    if (!vir::parse(&unit, text.data(), text.size(), &error)) {
        fprintf(stdout, "selftest: binary: %u:%u: %s\n", error.line, error.col,
                error.message.data());
        vir::unit_free(&unit);
        return 1;
    }
    common::Buffer bytes{};
    vir::unit_write(&bytes, &unit);
    vir::unit_free(&unit);
    auto refused = [&](size_t n) {
        vir::Unit read{};
        vir::unit_init(&read);
        const bool wrong = vir::unit_read(&read, bytes.p, n) != nullptr;
        vir::unit_free(&read);
        return wrong;
    };
    bad += refused(bytes.n);
    for (size_t n = 0; n < bytes.n; n++)
        bad += !refused(n);
    for (size_t i = 0; i < bytes.n; i++) {
        bytes.p[i] ^= 0x41;
        bad += !refused(bytes.n);
        bytes.p[i] ^= 0x41;
    }
    /* (any may still be a unit: it is only not to read outside the bytes) */
    for (size_t i = HEADER; i + 4 <= bytes.n; i++) {
        std::array<char, 4> was{};
        memcpy(was.data(), bytes.p + i, 4);
        memset(bytes.p + i, 0xff, 4);
        const uint64_t hash =
            common::hash_fnv1a(bytes.p + HEADER, bytes.n - HEADER);
        memcpy(bytes.p + HASH, &hash, sizeof hash);
        refused(bytes.n);
        memcpy(bytes.p + i, was.data(), 4);
    }
    common::buffer_append(&bytes, "", 1);
    bad += !refused(bytes.n);
    common::buffer_release(&bytes);
    if (bad)
        fprintf(stdout, "selftest: binary: %d wrong answers\n", bad);
    return bad;
}

} // namespace virtest
