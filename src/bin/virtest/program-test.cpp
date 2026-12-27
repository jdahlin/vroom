/*
 * virtest --selftest's tests of vir::run_program (vir/interpret.h), which runs a program and not a function
 * on made up arguments: what it does with an invoke and with the C library's functions that round, and a
 * coroutine that coroutine_split() has taken apart (SPEC-vir.md 8.9), called until it has ended.
 */
#include "program-test.h"
#include "vir/coroutine.h"
#include "vir/interpret.h"
#include "vir/vir.h"
#include <array>
#include <bit>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>

namespace virtest
{

namespace
{

/* a unit whose last function, given an address, writes eight long numbers there */
class ProgramTest
{
  public:
    ProgramTest(const char *of, const char *text) : name(of)
    {
        vir::ParseError error{};
        vir::unit_init(&unit);
        if (!vir::parse(&unit, text, strlen(text), &error)) {
            printf("selftest: %s: %u:%u: %s\n", name, error.line, error.col,
                   error.message);
            is_right = false;
        }
    }
    ~ProgramTest()
    {
        vir::unit_free(&unit);
    }
    ProgramTest(const ProgramTest &) = delete;
    ProgramTest &operator=(const ProgramTest &) = delete;

    /* the first function is a coroutine, whose frame has to be of `size` bytes */
    void split(uint64_t size)
    {
        if (!is_right)
            return;
        vir::Function f{};
        vir::CoroutineFrame frame{.size = 4, .align = 4};
        vir::function_load(&f, &unit, 0);
        is_right = vir::coroutine_split(&f, frame) && verified(&f);
        vir::function_store(&unit, 0, &f);
        if (frame.size != size) {
            printf("selftest: %s: a frame of %llu bytes, not %llu\n", name,
                   static_cast<unsigned long long>(frame.size),
                   static_cast<unsigned long long>(size));
            is_right = false;
        }
    }

    /* 0: the program wrote what it should; 1: not */
    int judge(const std::array<uint64_t, 8> &wanted)
    {
        if (!is_right)
            return 1;
        for (uint32_t i = 0; i < unit.functions.size(); i++) {
            vir::Function f{};
            vir::function_load(&f, &unit, i);
            if (!verified(&f))
                return 1;
        }
        constexpr uint64_t steps = 10000;
        const vir::RunHost host = {.context = this,
                                   .function = function,
                                   .data = no_data,
                                   .size = no_size,
                                   .name = symbol_name,
                                   .finish = finish};
        std::array<uint8_t, sizeof wanted> bytes{};
        const vir::RunReport report =
            vir::run_program(&unit.functions[unit.functions.size() - 1], host,
                             steps, bytes.data(), bytes.size());
        const auto made = std::bit_cast<std::array<uint64_t, 8>>(bytes);
        if (report.status == vir::RunStatus::Ok && made == wanted)
            return 0;
        printf("selftest: %s: %s %s\n", name,
               vir::run_status_name(report.status), report.message.data());
        for (size_t i = 0; i < made.size(); i++)
            printf("  0x%llx, not 0x%llx\n",
                   static_cast<unsigned long long>(made[i]),
                   static_cast<unsigned long long>(wanted[i]));
        return 1;
    }

  private:
    bool verified(vir::Function *f)
    {
        common::Buffer why = {.p = nullptr};
        const bool is = !vir::verify(f, &unit, &why, 5);
        if (!is)
            printf("selftest: %s: %.*s", name, static_cast<int>(why.n), why.p);
        free(why.p);
        return is;
    }
    static const vir::Function *function(void *context, uint32_t symbol)
    {
        const vir::Unit &u = static_cast<ProgramTest *>(context)->unit;
        for (uint32_t i = 0; i < u.functions.size(); i++)
            if (u.function_symbols[i] == symbol)
                return &u.functions[i];
        return nullptr;
    }
    static bool no_data(void *context, uint32_t symbol, vir::RunData *out)
    {
        static_cast<void>(context);
        static_cast<void>(symbol);
        static_cast<void>(out);
        return false;
    }
    static uint64_t no_size(void *context, uint32_t symbol)
    {
        static_cast<void>(context);
        static_cast<void>(symbol);
        return 0;
    }
    static std::string_view symbol_name(void *context, uint32_t symbol)
    {
        return static_cast<ProgramTest *>(context)->unit.symbols[symbol].name;
    }
    static bool finish(void *context, const vir::RunMemory &memory)
    {
        static_cast<void>(context);
        static_cast<void>(memory);
        return true;
    }

    const char *name;
    vir::Unit unit = {.version = 0};
    bool is_right = true;
};

int invoke()
{
    ProgramTest t("program: invoke", R"(vir 1
target x86_64-linux
extern @__gxx_personality_v0
sig %f = (int) -> none
sig %g = (int) -> int
func @twice %g {
b0:
  v0:i64 = param 0.0
  v1:i64 = add v0, v0
  ret v1
}
func @f %f personality @__gxx_personality_v0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = invoke @twice %g (21:i64) -> b1 unwind b2
b1:
  store.8 v0, v1
  ret
b2 lpad:
  v2:multi = landingpad cleanup
  v3:ptr = proj v2, 0
  store.8 v0, 1:i64
  resume v3
}
)");
    return t.judge({42});
}

int rounding()
{
    ProgramTest t("program: rounding", R"(vir 1
target x86_64-linux
extern @floor
extern @ceil
extern @trunc
extern @round
extern @rint
extern @roundf
extern @ceilf
extern @fma
sig %f = (int) -> none
sig %d = (f64) -> f64
sig %s = (f32) -> f32
sig %a = (f64, f64, f64) -> f64
func @f %f {
b0:
  v0:ptr = param 0.0
  v1:f64 = call @floor %d (-0x1.4p+1:f64)
  store.8 v0, v1
  v2:f64 = call @ceil %d (-0x1.4p+1:f64)
  v3:ptr = ptradd v0, 8:i64
  store.8 v3, v2
  v4:f64 = call @trunc %d (0x1.cp+1:f64)
  v5:ptr = ptradd v0, 16:i64
  store.8 v5, v4
  v6:f64 = call @round %d (0x1.4p+1:f64)
  v7:ptr = ptradd v0, 24:i64
  store.8 v7, v6
  v8:f64 = call @rint %d (0x1.4p+1:f64)
  v9:ptr = ptradd v0, 32:i64
  store.8 v9, v8
  v10:f32 = call @roundf %s (-0x1.8p+0:f32)
  v11:ptr = ptradd v0, 40:i64
  store.4 v11, v10
  v12:f32 = call @ceilf %s (0x1.8p+0:f32)
  v13:ptr = ptradd v0, 48:i64
  store.4 v13, v12
  v14:f64 = call @fma %a (0x1.0000008p+0:f64, 0x1.0000008p+0:f64, -0x1.000001p+0:f64)
  v15:ptr = ptradd v0, 56:i64
  store.8 v15, v14
  ret
}
)");
    /* -3, -2, 3, 3, 2, -2 and 2 of 4 bytes, and 2^-50: the product alone, rounded, loses it */
    return t.judge({0xc008000000000000, 0xc000000000000000, 0x4008000000000000,
                    0x4008000000000000, 0x4000000000000000, 0xc0000000,
                    0x40000000, 0x3cd0000000000000});
}

int coroutine()
{
    /* yields 5, 8, 11 through its second argument, which is another address each time */
    ProgramTest t("program: coroutine", R"(vir 1
target x86_64-linux
sig %f = (int) -> none
sig %c = (int, int) -> none
func @c %c {
  slot $0 size 8 align 8
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  store.8 $0, 3:i64
  br b1(5:i64)
b1(v2:i64):
  store.8 v1, v2
  suspend b2 []
b2:
  v3:i64 = load.8u $0
  v4:i64 = add v2, v3
  v5:i32 = icmp.slt v4, 12
  brif v5, b3, b4
b3:
  br b1(v4)
b4:
  store.8 v1, -1:i64
  ret
}
func @f %f {
  slot $0 size 24 align 8
b0:
  v0:ptr = param 0.0
  memset $0, 0:i32, 24
  call @c %c ($0, v0)
  v1:ptr = ptradd v0, 8:i64
  call @c %c ($0, v1)
  v2:ptr = ptradd v0, 16:i64
  call @c %c ($0, v2)
  v3:ptr = ptradd v0, 24:i64
  call @c %c ($0, v3)
  ret
}
)");
    constexpr uint64_t frame = 24;
    t.split(frame);
    return t.judge({5, 8, 11, ~uint64_t{0}});
}

} // namespace

int program_selftest()
{
    return invoke() + rounding() + coroutine();
}

} // namespace virtest
