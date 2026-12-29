/* The host's usable CPU features (host-cpu.h). */
#include "host-cpu.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_MSC_VER)
#include <intrin.h>
#elif defined(__x86_64__)
#include <cpuid.h>
#elif defined(__aarch64__) && defined(__linux__)
#include <asm/hwcap.h>
#include <sys/auxv.h>
#endif

namespace vtest_suite
{

namespace
{

enum class State { None, Avx, Avx512, Amx };

struct Bit {
    const char *name;
    unsigned leaf, subleaf, reg, bit; /* reg: 0 EAX, 1 EBX, 2 ECX, 3 EDX */
    State state;
};

constexpr std::array<Bit, 74> bits = {{
    {.name = "sse",
     .leaf = 1,
     .subleaf = 0,
     .reg = 3,
     .bit = 25,
     .state = State::None},
    {.name = "sse2",
     .leaf = 1,
     .subleaf = 0,
     .reg = 3,
     .bit = 26,
     .state = State::None},
    {.name = "fxsr",
     .leaf = 1,
     .subleaf = 0,
     .reg = 3,
     .bit = 24,
     .state = State::None},
    {.name = "sse3",
     .leaf = 1,
     .subleaf = 0,
     .reg = 2,
     .bit = 0,
     .state = State::None},
    {.name = "pclmul",
     .leaf = 1,
     .subleaf = 0,
     .reg = 2,
     .bit = 1,
     .state = State::None},
    {.name = "ssse3",
     .leaf = 1,
     .subleaf = 0,
     .reg = 2,
     .bit = 9,
     .state = State::None},
    {.name = "sse4.1",
     .leaf = 1,
     .subleaf = 0,
     .reg = 2,
     .bit = 19,
     .state = State::None},
    {.name = "sse4.2",
     .leaf = 1,
     .subleaf = 0,
     .reg = 2,
     .bit = 20,
     .state = State::None},
    {.name = "aes",
     .leaf = 1,
     .subleaf = 0,
     .reg = 2,
     .bit = 25,
     .state = State::None},
    {.name = "xsave",
     .leaf = 1,
     .subleaf = 0,
     .reg = 2,
     .bit = 26,
     .state = State::None},
    {.name = "rdrnd",
     .leaf = 1,
     .subleaf = 0,
     .reg = 2,
     .bit = 30,
     .state = State::None},
    {.name = "popcnt",
     .leaf = 1,
     .subleaf = 0,
     .reg = 2,
     .bit = 23,
     .state = State::None},
    {.name = "lzcnt",
     .leaf = 0x80000001,
     .subleaf = 0,
     .reg = 2,
     .bit = 5,
     .state = State::None},
    {.name = "fma",
     .leaf = 1,
     .subleaf = 0,
     .reg = 2,
     .bit = 12,
     .state = State::Avx},
    {.name = "avx",
     .leaf = 1,
     .subleaf = 0,
     .reg = 2,
     .bit = 28,
     .state = State::Avx},
    {.name = "f16c",
     .leaf = 1,
     .subleaf = 0,
     .reg = 2,
     .bit = 29,
     .state = State::Avx},
    {.name = "fsgsbase",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 0,
     .state = State::None},
    {.name = "bmi",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 3,
     .state = State::None},
    {.name = "hle",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 4,
     .state = State::None},
    {.name = "avx2",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 5,
     .state = State::Avx},
    {.name = "bmi2",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 8,
     .state = State::None},
    {.name = "rtm",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 11,
     .state = State::None},
    {.name = "rdseed",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 18,
     .state = State::None},
    {.name = "adx",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 19,
     .state = State::None},
    {.name = "clflushopt",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 23,
     .state = State::None},
    {.name = "clwb",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 24,
     .state = State::None},
    {.name = "sha",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 29,
     .state = State::None},
    {.name = "avx512f",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 16,
     .state = State::Avx512},
    {.name = "avx512dq",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 17,
     .state = State::Avx512},
    {.name = "avx512ifma",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 21,
     .state = State::Avx512},
    {.name = "avx512cd",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 28,
     .state = State::Avx512},
    {.name = "avx512bw",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 30,
     .state = State::Avx512},
    {.name = "avx512vl",
     .leaf = 7,
     .subleaf = 0,
     .reg = 1,
     .bit = 31,
     .state = State::Avx512},
    {.name = "avx512vbmi",
     .leaf = 7,
     .subleaf = 0,
     .reg = 2,
     .bit = 1,
     .state = State::Avx512},
    {.name = "waitpkg",
     .leaf = 7,
     .subleaf = 0,
     .reg = 2,
     .bit = 5,
     .state = State::None},
    {.name = "avx512vbmi2",
     .leaf = 7,
     .subleaf = 0,
     .reg = 2,
     .bit = 6,
     .state = State::Avx512},
    {.name = "gfni",
     .leaf = 7,
     .subleaf = 0,
     .reg = 2,
     .bit = 8,
     .state = State::None},
    {.name = "vaes",
     .leaf = 7,
     .subleaf = 0,
     .reg = 2,
     .bit = 9,
     .state = State::Avx},
    {.name = "vpclmulqdq",
     .leaf = 7,
     .subleaf = 0,
     .reg = 2,
     .bit = 10,
     .state = State::Avx},
    {.name = "avx512vnni",
     .leaf = 7,
     .subleaf = 0,
     .reg = 2,
     .bit = 11,
     .state = State::Avx512},
    {.name = "avx512bitalg",
     .leaf = 7,
     .subleaf = 0,
     .reg = 2,
     .bit = 12,
     .state = State::Avx512},
    {.name = "avx512vpopcntdq",
     .leaf = 7,
     .subleaf = 0,
     .reg = 2,
     .bit = 14,
     .state = State::Avx512},
    {.name = "rdpid",
     .leaf = 7,
     .subleaf = 0,
     .reg = 2,
     .bit = 22,
     .state = State::None},
    {.name = "cldemote",
     .leaf = 7,
     .subleaf = 0,
     .reg = 2,
     .bit = 25,
     .state = State::None},
    {.name = "movdiri",
     .leaf = 7,
     .subleaf = 0,
     .reg = 2,
     .bit = 27,
     .state = State::None},
    {.name = "movdir64b",
     .leaf = 7,
     .subleaf = 0,
     .reg = 2,
     .bit = 28,
     .state = State::None},
    {.name = "enqcmd",
     .leaf = 7,
     .subleaf = 0,
     .reg = 2,
     .bit = 29,
     .state = State::None},
    {.name = "avx512vp2intersect",
     .leaf = 7,
     .subleaf = 0,
     .reg = 3,
     .bit = 8,
     .state = State::Avx512},
    {.name = "serialize",
     .leaf = 7,
     .subleaf = 0,
     .reg = 3,
     .bit = 14,
     .state = State::None},
    {.name = "tsxldtrk",
     .leaf = 7,
     .subleaf = 0,
     .reg = 3,
     .bit = 16,
     .state = State::None},
    {.name = "amx-bf16",
     .leaf = 7,
     .subleaf = 0,
     .reg = 3,
     .bit = 22,
     .state = State::Amx},
    {.name = "avx512fp16",
     .leaf = 7,
     .subleaf = 0,
     .reg = 3,
     .bit = 23,
     .state = State::Avx512},
    {.name = "amx-tile",
     .leaf = 7,
     .subleaf = 0,
     .reg = 3,
     .bit = 24,
     .state = State::Amx},
    {.name = "amx-int8",
     .leaf = 7,
     .subleaf = 0,
     .reg = 3,
     .bit = 25,
     .state = State::Amx},
    {.name = "sha512",
     .leaf = 7,
     .subleaf = 1,
     .reg = 0,
     .bit = 0,
     .state = State::Avx},
    {.name = "sm3",
     .leaf = 7,
     .subleaf = 1,
     .reg = 0,
     .bit = 1,
     .state = State::Avx},
    {.name = "sm4",
     .leaf = 7,
     .subleaf = 1,
     .reg = 0,
     .bit = 2,
     .state = State::Avx},
    {.name = "raoint",
     .leaf = 7,
     .subleaf = 1,
     .reg = 0,
     .bit = 3,
     .state = State::None},
    {.name = "avxvnni",
     .leaf = 7,
     .subleaf = 1,
     .reg = 0,
     .bit = 4,
     .state = State::Avx},
    {.name = "avx512bf16",
     .leaf = 7,
     .subleaf = 1,
     .reg = 0,
     .bit = 5,
     .state = State::Avx512},
    {.name = "cmpccxadd",
     .leaf = 7,
     .subleaf = 1,
     .reg = 0,
     .bit = 7,
     .state = State::None},
    {.name = "amx-fp16",
     .leaf = 7,
     .subleaf = 1,
     .reg = 0,
     .bit = 21,
     .state = State::Amx},
    {.name = "amx-complex",
     .leaf = 7,
     .subleaf = 1,
     .reg = 3,
     .bit = 8,
     .state = State::Amx},
    {.name = "avxneconvert",
     .leaf = 7,
     .subleaf = 1,
     .reg = 3,
     .bit = 5,
     .state = State::Avx},
    {.name = "ptwrite",
     .leaf = 0x14,
     .subleaf = 0,
     .reg = 1,
     .bit = 4,
     .state = State::None},
    {.name = "xsaveopt",
     .leaf = 0xd,
     .subleaf = 1,
     .reg = 0,
     .bit = 0,
     .state = State::None},
    {.name = "xsavec",
     .leaf = 0xd,
     .subleaf = 1,
     .reg = 0,
     .bit = 1,
     .state = State::None},
    {.name = "sse4a",
     .leaf = 0x80000001,
     .subleaf = 0,
     .reg = 2,
     .bit = 6,
     .state = State::None},
    {.name = "xop",
     .leaf = 0x80000001,
     .subleaf = 0,
     .reg = 2,
     .bit = 11,
     .state = State::Avx},
    {.name = "lwp",
     .leaf = 0x80000001,
     .subleaf = 0,
     .reg = 2,
     .bit = 15,
     .state = State::None},
    {.name = "tbm",
     .leaf = 0x80000001,
     .subleaf = 0,
     .reg = 2,
     .bit = 21,
     .state = State::None},
    {.name = "mwaitx",
     .leaf = 0x80000001,
     .subleaf = 0,
     .reg = 2,
     .bit = 29,
     .state = State::None},
    {.name = "clzero",
     .leaf = 0x80000008,
     .subleaf = 0,
     .reg = 1,
     .bit = 0,
     .state = State::None},
    {.name = "rdpru",
     .leaf = 0x80000008,
     .subleaf = 0,
     .reg = 1,
     .bit = 4,
     .state = State::None},
}};

#if defined(_MSC_VER) || defined(__x86_64__)
std::array<unsigned, 4> cpuid_registers(unsigned leaf, unsigned subleaf)
{
    std::array<unsigned, 4> r = {};
#if defined(_MSC_VER)
    std::array<int, 4> m = {};
    __cpuidex(m.data(), static_cast<int>(leaf), static_cast<int>(subleaf));
    for (size_t i = 0; i < 4; i++)
        r[i] = static_cast<unsigned>(m[i]);
#else
    __cpuid_count(leaf, subleaf, r[0], r[1], r[2], r[3]);
#endif
    return r;
}

unsigned long long xcr0()
{
#if defined(_MSC_VER)
    return _xgetbv(0);
#else
    unsigned eax = 0;
    unsigned edx = 0;
    __asm__ volatile("xgetbv" : "=a"(eax), "=d"(edx) : "c"(0));
    return (static_cast<unsigned long long>(edx) << 32) | eax;
#endif
}

bool state_saved(State s)
{
    if (!(cpuid_registers(1, 0)[2] >> 27 & 1))
        return false; /* no OSXSAVE: the OS saves no extended state */
    unsigned long long x = xcr0();
    if (s == State::Avx)
        return (x & 0x6) == 0x6;
    if (s == State::Avx512)
        return (x & 0xe6) == 0xe6;
    if (s == State::Amx)
        return (x & 0x60000) == 0x60000 && (x & 0xe6) == 0xe6;
    return true;
}

bool cpuid_has(const Bit &b)
{
    unsigned maximum = cpuid_registers(b.leaf & 0x80000000, 0)[0];
    if (b.leaf > maximum)
        return false;
    std::array<unsigned, 4> r = cpuid_registers(b.leaf, b.subleaf);
    return (r[b.reg] >> b.bit & 1) && state_saved(b.state);
}
#else
bool cpuid_has(const Bit &)
{
    return false;
}
#endif

/* arm64's features, as the kernel reports them to a process */
bool a64_has([[maybe_unused]] const char *name)
{
#if defined(__aarch64__) && defined(__linux__)
    const unsigned long first = getauxval(AT_HWCAP);
    const unsigned long second = getauxval(AT_HWCAP2);
    const struct {
        const char *name;
        unsigned long word, bits;
    } features[] = {
        {"sve", first, HWCAP_SVE},
        {"fp16", first, HWCAP_FPHP | HWCAP_ASIMDHP},
        {"rdma", first, HWCAP_ASIMDRDM},
        {"dotprod", first, HWCAP_ASIMDDP},
        {"aes", first, HWCAP_AES | HWCAP_PMULL},
        {"sha2", first, HWCAP_SHA1 | HWCAP_SHA2},
        {"sha3", first, HWCAP_SHA3 | HWCAP_SHA512},
        {"sm4", first, HWCAP_SM3 | HWCAP_SM4},
        {"fp16fml", first, HWCAP_ASIMDFHM},
        {"fcma", first, HWCAP_FCMA},
        {"crc", first, HWCAP_CRC32},
        {"jscvt", first, HWCAP_JSCVT},
        {"frintts", second, HWCAP2_FRINT},
        {"i8mm", second, HWCAP2_I8MM},
        {"bf16", second, HWCAP2_BF16},
    };
    for (const auto &feature : features)
        if (!strcmp(name, feature.name))
            return (feature.word & feature.bits) == feature.bits;
#endif
    return false;
}

bool in_list(const char *list, const char *name)
{
    if (!list)
        return false;
    size_t n = strlen(name);
    for (const char *p = list; *p;) {
        const char *end = strchr(p, ',');
        size_t len = strlen(p);
        if (end)
            len = static_cast<size_t>(end - p);
        if (len == n && !strncmp(p, name, n))
            return true;
        if (!end)
            break;
        p = end + 1;
    }
    return false;
}

const char *override_mask = nullptr;
const char *override_claim = nullptr;

bool usable(const char *name)
{
    if (in_list(override_mask, name))
        return false;
    if (in_list(override_claim, name))
        return true;
    for (const Bit &b : bits)
        if (!strcmp(b.name, name))
            return cpuid_has(b);
    return a64_has(name);
}

} // namespace

void host_cpu_override(const char *mask, const char *claim)
{
    override_mask = mask;
    override_claim = claim;
}

const char *host_cpu_first_missing(const char *list)
{
    static std::array<char, 64> name;
    /* "a|b": either (the tables' alternatives): missing only when every one is */
    if (list && strchr(list, '|')) {
        std::array<char, 128> alternatives = {};
        snprintf(alternatives.data(), alternatives.size(), "%s", list);
        char *rest = alternatives.data();
        const char *first = nullptr;
        while (char *one = strsep(&rest, "|")) {
            const char *missing = host_cpu_first_missing(one);
            if (!missing)
                return nullptr;
            if (!first)
                first = missing;
        }
        snprintf(name.data(), name.size(), "%s", list);
        return name.data();
    }
    for (const char *p = list; p && *p;) {
        const char *end = strchr(p, ',');
        size_t len = strlen(p);
        if (end)
            len = static_cast<size_t>(end - p);
        if (len && len < name.size()) {
            memcpy(name.data(), p, len);
            name[len] = 0;
            if (!usable(name.data()))
                return name.data();
        }
        if (!end)
            break;
        p = end + 1;
    }
    return nullptr;
}

bool host_cpu_has_features(const char *list)
{
    return host_cpu_first_missing(list) == nullptr;
}

} // namespace vtest_suite
