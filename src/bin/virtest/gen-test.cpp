/*
 * virtest --selftest's tests of codegen/gen (include/codegen/gen.h,
 * doc/PLAN-cxx-vir.md CV1): functions built through the library, verified,
 * and run by VIR's interpreter against the values C computes.
 */
#include <array>
#include <stdio.h>
#include <string.h>

#include "codegen/gen.h"
#include "vir/interpret.h"
#include "gen-test.h"

namespace virtest
{
namespace
{
using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using codegen::gen::Label;
using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Signature;
using codegen::gen::Value;

constexpr vir::Target target = vir::Target::X8664linux;

/* the value a run of f(argument) returns: the log's `ret` line's value */
bool run(vir::Function *f, vir::Unit *u, int64_t argument, int64_t *result)
{
    common::Buffer log = {.p = nullptr};
    vir::RunOptions options;
    auto a = static_cast<uint64_t>(argument);
    options.args = &a;
    options.arg_count = 1;
    vir::RunReport r = vir::run(f, u, options, &log);
    bool ok = false;
    if (r.status == vir::RunStatus::Ok) {
        const char *s = static_cast<const char *>(log.p);
        const char *ret = nullptr;
        if (s)
            ret = strstr(s, "ret ");
        unsigned long long v = 0;
        if (ret && sscanf(ret, "ret %*[^:]:%llx", &v) == 1) {
            *result = static_cast<int64_t>(v);
            ok = true;
        }
    }
    if (!ok)
        printf("gen selftest: run: %s %s\n%.*s", vir::run_status_name(r.status),
               r.message.data(), static_cast<int>(log.n),
               static_cast<const char *>(log.p));
    free(log.p);
    return ok;
}

bool verified(vir::Function *f, vir::Unit *u, const char *name)
{
    common::Buffer out = {.p = nullptr};
    uint32_t n = vir::verify(f, u, &out, 5);
    if (n) {
        printf("gen selftest: %s: %u verifier failures\n%.*s", name, n,
               static_cast<int>(out.n), static_cast<const char *>(out.p));
        out.n = 0;
        vir::print_function(&out, u, f);
        printf("%.*s", static_cast<int>(out.n),
               static_cast<const char *>(out.p));
    }
    free(out.p);
    return n == 0;
}

/* int f(int n) { int s = 0; for (int i = 0; i < n; i++) s += i * 3;
                  return s > 10 ? -s : s; } */
int64_t loop_reference(int64_t n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += i * 3;
    if (s > 10)
        return -s;
    return s;
}

bool build_loop(vir::Function *f, uint32_t symbol)
{
    Signature signature;
    signature.result(Scalar::I32);
    signature.parameter(Scalar::I32);
    FunctionBuilder b(f, target, symbol, signature);
    Value n = b.from_piece(b.parameter(0, Scalar::I32), Scalar::I32);
    Place s = {.address = b.slot(4, 4), .scalar = Scalar::I32, .align = 4};
    Place i = {.address = b.slot(4, 4), .scalar = Scalar::I32, .align = 4};
    Value zero = b.integer(vir::Type::I32, 0);
    b.store(s, zero);
    b.store(i, zero);
    Label head = b.label(), body = b.label(), done = b.label(),
          negative = b.label();
    b.place(head);
    b.branch_if(b.compare(Compare::Lt, b.load(i), n, true), body, done);
    b.place(body);
    Value product = b.binary(Binary::Mul, b.load(i),
                             b.integer(vir::Type::I32, 3), true, true);
    b.store(s, b.binary(Binary::Add, b.load(s), product, true, true));
    b.store(i, b.binary(Binary::Add, b.load(i), b.integer(vir::Type::I32, 1),
                        true, true));
    b.branch(head);
    b.place(done);
    Label positive = b.label();
    b.branch_if(
        b.compare(Compare::Gt, b.load(s), b.integer(vir::Type::I32, 10), true),
        negative, positive);
    b.place(negative);
    b.return_value(b.convert(b.negate(b.load(s)), Scalar::I32, Scalar::I64));
    b.place(positive);
    b.return_value(b.convert(b.load(s), Scalar::I32, Scalar::I64));
    return b.finish();
}

/* long f(long x) { return (long)(signed char)x + (unsigned short)x
                         + (long)(unsigned)(int)x + (long)(double)x / 2; } */
int64_t conversion_reference(int64_t x)
{
    return static_cast<int64_t>(static_cast<signed char>(x)) +
           static_cast<unsigned short>(x) +
           static_cast<int64_t>(static_cast<unsigned>(static_cast<int>(x))) +
           static_cast<int64_t>(static_cast<double>(x)) / 2;
}

bool build_conversions(vir::Function *f, uint32_t symbol)
{
    Signature signature;
    signature.result(Scalar::I64);
    signature.parameter(Scalar::I64);
    FunctionBuilder b(f, target, symbol, signature);
    Value x = b.from_piece(b.parameter(0, Scalar::I64), Scalar::I64);
    Value c = b.convert(b.convert(x, Scalar::I64, Scalar::I8), Scalar::I8,
                        Scalar::I64);
    Value h = b.convert(b.convert(x, Scalar::I64, Scalar::U16), Scalar::U16,
                        Scalar::I64);
    Value u = b.convert(b.convert(b.convert(x, Scalar::I64, Scalar::I32),
                                  Scalar::I32, Scalar::U32),
                        Scalar::U32, Scalar::I64);
    Value d = b.convert(b.convert(x, Scalar::I64, Scalar::F64), Scalar::F64,
                        Scalar::I64);
    d = b.binary(Binary::Div, d, b.integer(vir::Type::I64, 2), true, false);
    Value sum = b.binary(Binary::Add, c, h, true, false);
    sum = b.binary(Binary::Add, sum, u, true, false);
    sum = b.binary(Binary::Add, sum, d, true, false);
    b.return_value(sum);
    return b.finish();
}

} // namespace

int gen_selftest()
{
    int failures = 0;
    vir::Unit u;
    vir::unit_init(&u);
    u.version = 1;
    u.target = target;
    std::array<uint32_t, 5> sg = {
        VIR_SIGNATURE_HEADER(1, 0),
        VIR_GROUP_WORD0(vir::VirGroupReg, 1, vir::VirClassInt, 0, 0, 0, 0), 0,
        VIR_GROUP_WORD0(vir::VirGroupReg, 1, vir::VirClassInt, 0, 0, 0, 0), 0};
    vir::unit_signature_words_intern(&u, sg.data(), 5);
    struct Case {
        const char *name;
        bool (*build)(vir::Function *, uint32_t);
        int64_t (*reference)(int64_t);
        std::array<int64_t, 6> arguments;
    };
    const std::array<Case, 2> cases = {{
        {.name = "loop",
         .build = build_loop,
         .reference = loop_reference,
         .arguments = {0, 1, 2, 3, 40}},
        {.name = "conversions",
         .build = build_conversions,
         .reference = conversion_reference,
         .arguments = {0, -1, 300, 0x1234567890, -70000, 9007199254740995}},
    }};
    for (const Case &k : cases) {
        uint32_t symbol = vir::unit_symbol_intern(&u, k.name, strlen(k.name));
        u.symbols[symbol].kind = vir::SymbolKind::Function;
        vir::Function f;
        if (!k.build(&f, symbol)) {
            printf("gen selftest: %s: not built\n", k.name);
            failures++;
            continue;
        }
        if (!verified(&f, &u, k.name)) {
            failures++;
            continue;
        }
        for (int64_t a : k.arguments) {
            int64_t got = 0;
            if (!run(&f, &u, a, &got)) {
                failures++;
                continue;
            }
            /* (an i32 result is the piece's low half) */
            int64_t want = k.reference(a);
            if (k.build == build_loop) {
                got = static_cast<int32_t>(got);
                want = static_cast<int32_t>(want);
            }
            if (got != want) {
                printf("gen selftest: %s(%lld) = %lld, want %lld\n", k.name,
                       static_cast<long long>(a), static_cast<long long>(got),
                       static_cast<long long>(want));
                failures++;
            }
        }
    }
    vir::unit_free(&u);
    return failures;
}

} // namespace virtest
