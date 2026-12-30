/*
 * The A64 encoder's Advanced SIMD instructions, but for the loads, moves, permutations and cryptography that
 * enc.cpp has: a table of a line for each form of an instruction, by the encoding classes of the Arm
 * Architecture Reference Manual ("Advanced SIMD three same", "... shift by immediate", ...).
 *
 * A form's word has the vector's size in bits 22 and 23 and its width in bit 30; a scalar form is the vector's
 * with bits 28 and 30 set.  A name with a `2` at its end is the form that uses the upper halves.
 */
#include "common/hash-table.h"
#include "common/hash.h"
#include "enc-internal.h"
#include "port/sync.h"
#include <array>
#include <string.h>

namespace as
{

namespace
{

enum class Form : uint8_t {
    Same,          /* Vd.T, Vn.T, Vm.T */
    FloatSame,     /* ... of floating-point numbers */
    Two,           /* Vd.T, Vn.T */
    FloatTwo,      /* ... of floating-point numbers */
    Zero,          /* Vd.T, Vn.T, #0 */
    FloatZero,     /* Vd.T, Vn.T, #0.0 */
    Right,         /* Vd.T, Vn.T, #shift: 1 to the element's bits */
    Left,          /* Vd.T, Vn.T, #shift: 0 to one less */
    Lane,          /* Vd.T, Vn.T, Vm.t[lane] */
    FloatLane,     /* ... of floating-point numbers */
    Long,          /* Vd.wide, Vn.T, Vm.T */
    Wide,          /* Vd.wide, Vn.wide, Vm.T */
    High,          /* Vd.T, Vn.wide, Vm.wide */
    LongLane,      /* Vd.wide, Vn.T, Vm.t[lane] */
    Narrow,        /* Vd.T, Vn.wide */
    FloatNarrow,   /* Vd.T, Vn.wide: the size is the wide one's */
    FloatWiden,    /* Vd.wide, Vn.T: the same */
    PairsLong,     /* Vd.wide, Vn.T: the wide vector is as long */
    NarrowRight,   /* Vd.T, Vn.wide, #shift */
    LongLeft,      /* Vd.wide, Vn.T, #shift */
    Extend,        /* Vd.wide, Vn.T */
    LongWhole,     /* Vd.wide, Vn.T, #the element's bits */
    Pair,          /* a scalar, Vn.2T */
    Across,        /* a scalar, Vn.T of floating-point numbers */
    AcrossInteger, /* a scalar, Vn.T */
    AcrossLong,    /* a scalar twice as wide, Vn.T */
    Immediate,     /* Vd.T, #number */
    Operands,      /* as `operands` says */
};

/* sizes of an element: bit n is 1 << n bytes */
constexpr uint8_t B = 1, H = 2, S = 4, D = 8;

struct Row {
    const char *name;
    Form form;
    uint8_t sizes;   /* of T */
    uint8_t scalars; /* ... for which there is a scalar form */
    uint32_t word;
    const char *operands; /* a letter for each (`operands_encode`) */
};

constexpr Row row(const char *name, Form form, uint32_t word,
                  unsigned sizes = B | H | S | D, unsigned scalars = 0)
{
    return {.name = name,
            .form = form,
            .sizes = static_cast<uint8_t>(sizes),
            .scalars = static_cast<uint8_t>(scalars),
            .word = word,
            .operands = nullptr};
}
constexpr Row row(const char *name, uint32_t word, const char *operands)
{
    return {.name = name,
            .form = Form::Operands,
            .sizes = 0,
            .scalars = 0,
            .word = word,
            .operands = operands};
}

using enum Form;

/* the forms of one name follow each other */
constexpr auto rows = std::to_array<Row>({
    row("abs", Two, 0x0e20b800, B | H | S | D, D),
    row("addhn", High, 0x0e204000, B | H | S),
    row("addp", Same, 0x0e20bc00, B | H | S | D),
    row("addp", 0x5ef1b800, "8D"),
    row("addv", AcrossInteger, 0x0e31b800, B | H | S),
    row("aesd", 0x4e285800, "BB"),
    row("aese", 0x4e284800, "BB"),
    row("aesimc", 0x4e287800, "BB"),
    row("aesmc", 0x4e286800, "BB"),
    row("bfcvt", 0x1e634000, "24"),
    row("bfcvtn", 0x0ea16800, "nS"),
    row("bfcvtn2", 0x4ea16800, "HS"),
    row("bfdot", 0x2e40fc00, "shh"),
    row("bfdot", 0x0f40f000, "shk"),
    row("bfmlalb", 0x2ec0fc00, "SHH"),
    row("bfmlalb", 0x0fc0f000, "SHe"),
    row("bfmlalt", 0x6ec0fc00, "SHH"),
    row("bfmlalt", 0x4fc0f000, "SHe"),
    row("bfmmla", 0x6e40ec00, "SHH"),
    row("bif", 0x2ee01c00, "bbb"),
    row("bit", 0x2ea01c00, "bbb"),
    row("bsl", 0x2e601c00, "bbb"),
    row("cls", Two, 0x0e204800, B | H | S),
    row("clz", Two, 0x2e204800, B | H | S),
    row("cmeq", Same, 0x2e208c00, B | H | S | D, D),
    row("cmeq", Zero, 0x0e209800, B | H | S | D, D),
    row("cmge", Same, 0x0e203c00, B | H | S | D, D),
    row("cmge", Zero, 0x2e208800, B | H | S | D, D),
    row("cmgt", Same, 0x0e203400, B | H | S | D, D),
    row("cmgt", Zero, 0x0e208800, B | H | S | D, D),
    row("cmhi", Same, 0x2e203400, B | H | S | D, D),
    row("cmhs", Same, 0x2e203c00, B | H | S | D, D),
    row("cmle", Zero, 0x2e209800, B | H | S | D, D),
    row("cmlt", Zero, 0x0e20a800, B | H | S | D, D),
    row("cmtst", Same, 0x0e208c00, B | H | S | D, D),
    row("cnt", 0x0e205800, "bb"),
    row("fabd", FloatSame, 0x2ea0d400, H | S | D, H | S | D),
    row("fabs", FloatTwo, 0x0ea0f800, H | S | D),
    row("facge", FloatSame, 0x2e20ec00, H | S | D, H | S | D),
    row("facgt", FloatSame, 0x2ea0ec00, H | S | D, H | S | D),
    row("fadd", FloatSame, 0x0e20d400, H | S | D),
    row("faddp", FloatSame, 0x2e20d400, H | S | D),
    row("faddp", Pair, 0x3e30d800, S | D),
    row("fcadd", 0x2e00e400, "fffr"),
    row("fcmeq", FloatSame, 0x0e20e400, H | S | D, H | S | D),
    row("fcmeq", FloatZero, 0x0ea0d800, H | S | D, H | S | D),
    row("fcmge", FloatSame, 0x2e20e400, H | S | D, H | S | D),
    row("fcmge", FloatZero, 0x2ea0c800, H | S | D, H | S | D),
    row("fcmgt", FloatSame, 0x2ea0e400, H | S | D, H | S | D),
    row("fcmgt", FloatZero, 0x0ea0c800, H | S | D, H | S | D),
    row("fcmla", 0x2e00c400, "fffq"),
    row("fcmla", 0x2f401000, "hhcp"),
    row("fcmla", 0x6f801000, "SSCp"),
    row("fcmle", FloatZero, 0x2ea0d800, H | S | D, H | S | D),
    row("fcmlt", FloatZero, 0x0ea0e800, H | S | D, H | S | D),
    row("fcvtas", FloatTwo, 0x0e21c800, H | S | D, H | S | D),
    row("fcvtau", FloatTwo, 0x2e21c800, H | S | D, H | S | D),
    row("fcvtl", FloatWiden, 0x0e217800, H | S),
    row("fcvtms", FloatTwo, 0x0e21b800, H | S | D, H | S | D),
    row("fcvtmu", FloatTwo, 0x2e21b800, H | S | D, H | S | D),
    row("fcvtn", FloatNarrow, 0x0e216800, H | S),
    row("fcvtns", FloatTwo, 0x0e21a800, H | S | D, H | S | D),
    row("fcvtnu", FloatTwo, 0x2e21a800, H | S | D, H | S | D),
    row("fcvtps", FloatTwo, 0x0ea1a800, H | S | D, H | S | D),
    row("fcvtpu", FloatTwo, 0x2ea1a800, H | S | D, H | S | D),
    row("fcvtxn", FloatNarrow, 0x2e216800, S, S),
    row("fcvtzs", FloatTwo, 0x0ea1b800, H | S | D, H | S | D),
    row("fcvtzs", Right, 0x0f00fc00, H | S | D, H | S | D),
    row("fcvtzu", FloatTwo, 0x2ea1b800, H | S | D, H | S | D),
    row("fcvtzu", Right, 0x2f00fc00, H | S | D, H | S | D),
    row("fdiv", FloatSame, 0x2e20fc00, H | S | D),
    row("fjcvtzs", 0x1e7e0000, "w8"),
    row("fmax", FloatSame, 0x0e20f400, H | S | D),
    row("fmaxnm", FloatSame, 0x0e20c400, H | S | D),
    row("fmaxnmp", FloatSame, 0x2e20c400, H | S | D),
    row("fmaxnmp", Pair, 0x3e30c800, S | D),
    row("fmaxnmv", Across, 0x0e30c800, H | S),
    row("fmaxp", FloatSame, 0x2e20f400, H | S | D),
    row("fmaxp", Pair, 0x3e30f800, S | D),
    row("fmaxv", Across, 0x0e30f800, H | S),
    row("fmin", FloatSame, 0x0ea0f400, H | S | D),
    row("fminnm", FloatSame, 0x0ea0c400, H | S | D),
    row("fminnmp", FloatSame, 0x2ea0c400, H | S | D),
    row("fminnmp", Pair, 0x3eb0c800, S | D),
    row("fminnmv", Across, 0x0eb0c800, H | S),
    row("fminp", FloatSame, 0x2ea0f400, H | S | D),
    row("fminp", Pair, 0x3eb0f800, S | D),
    row("fminv", Across, 0x0eb0f800, H | S),
    row("fmla", FloatSame, 0x0e20cc00, H | S | D),
    row("fmla", FloatLane, 0x0f001000, H | S | D, H | S | D),
    row("fmlal", 0x0e20ec00, "smm"),
    row("fmlal", 0x0f800000, "sme"),
    row("fmlal2", 0x2e20cc00, "smm"),
    row("fmlal2", 0x2f808000, "sme"),
    row("fmls", FloatSame, 0x0ea0cc00, H | S | D),
    row("fmls", FloatLane, 0x0f005000, H | S | D, H | S | D),
    row("fmlsl", 0x0ea0ec00, "smm"),
    row("fmlsl", 0x0f804000, "sme"),
    row("fmlsl2", 0x2ea0cc00, "smm"),
    row("fmlsl2", 0x2f80c000, "sme"),
    row("fmov", Immediate, 0x0f00f400, S | D),
    row("fmul", FloatSame, 0x2e20dc00, H | S | D),
    row("fmul", FloatLane, 0x0f009000, H | S | D, H | S | D),
    row("fmulx", FloatSame, 0x0e20dc00, H | S | D, H | S | D),
    row("fmulx", FloatLane, 0x2f009000, H | S | D, H | S | D),
    row("fneg", FloatTwo, 0x2ea0f800, H | S | D),
    row("frecpe", FloatTwo, 0x0ea1d800, H | S | D, H | S | D),
    row("frecps", FloatSame, 0x0e20fc00, H | S | D, H | S | D),
    row("frecpx", FloatTwo, 0x0ea1f800, 0, H | S | D),
    row("frint32x", FloatTwo, 0x2e21e800, S | D),
    row("frint32x", 0x1e28c000, "44"),
    row("frint32x", 0x1e68c000, "88"),
    row("frint32z", FloatTwo, 0x0e21e800, S | D),
    row("frint32z", 0x1e284000, "44"),
    row("frint32z", 0x1e684000, "88"),
    row("frint64x", FloatTwo, 0x2e21f800, S | D),
    row("frint64x", 0x1e29c000, "44"),
    row("frint64x", 0x1e69c000, "88"),
    row("frint64z", FloatTwo, 0x0e21f800, S | D),
    row("frint64z", 0x1e294000, "44"),
    row("frint64z", 0x1e694000, "88"),
    row("frinta", FloatTwo, 0x2e218800, H | S | D),
    row("frinti", FloatTwo, 0x2ea19800, H | S | D),
    row("frintm", FloatTwo, 0x0e219800, H | S | D),
    row("frintn", FloatTwo, 0x0e218800, H | S | D),
    row("frintp", FloatTwo, 0x0ea18800, H | S | D),
    row("frintx", FloatTwo, 0x2e219800, H | S | D),
    row("frintz", FloatTwo, 0x0ea19800, H | S | D),
    row("frsqrte", FloatTwo, 0x2ea1d800, H | S | D, H | S | D),
    row("frsqrts", FloatSame, 0x0ea0fc00, H | S | D, H | S | D),
    row("fsqrt", FloatTwo, 0x2ea1f800, H | S | D),
    row("fsub", FloatSame, 0x0ea0d400, H | S | D),
    row("mla", Same, 0x0e209400, B | H | S),
    row("mla", Lane, 0x2f000000, H | S),
    row("mls", Same, 0x2e209400, B | H | S),
    row("mls", Lane, 0x2f004000, H | S),
    row("mul", Same, 0x0e209c00, B | H | S),
    row("mul", Lane, 0x0f008000, H | S),
    row("neg", Two, 0x2e20b800, B | H | S | D, D),
    row("pmul", 0x2e209c00, "bbb"),
    row("raddhn", High, 0x2e204000, B | H | S),
    row("rax1", 0xce608c00, "DDD"),
    row("rshrn", NarrowRight, 0x0f008c00, B | H | S),
    row("rsubhn", High, 0x2e206000, B | H | S),
    row("saba", Same, 0x0e207c00, B | H | S),
    row("sabal", Long, 0x0e205000, B | H | S),
    row("sabd", Same, 0x0e207400, B | H | S),
    row("sabdl", Long, 0x0e207000, B | H | S),
    row("sadalp", PairsLong, 0x0e206800, B | H | S),
    row("saddl", Long, 0x0e200000, B | H | S),
    row("saddlp", PairsLong, 0x0e202800, B | H | S),
    row("saddlv", AcrossLong, 0x0e303800, B | H | S),
    row("saddw", Wide, 0x0e201000, B | H | S),
    row("scvtf", FloatTwo, 0x0e21d800, H | S | D, H | S | D),
    row("scvtf", Right, 0x0f00e400, H | S | D, H | S | D),
    row("sdot", 0x0e809400, "sbb"),
    row("sdot", 0x0f80e000, "sbg"),
    row("shadd", Same, 0x0e200400, B | H | S),
    row("shl", Left, 0x0f005400, B | H | S | D, D),
    row("shll", LongWhole, 0x2e213800, B | H | S),
    row("shrn", NarrowRight, 0x0f008400, B | H | S),
    row("shsub", Same, 0x0e202400, B | H | S),
    row("sli", Left, 0x2f005400, B | H | S | D, D),
    row("sm3partw1", 0xce60c000, "SSS"),
    row("sm3partw2", 0xce60c400, "SSS"),
    row("sm3ss1", 0xce400000, "SSSS"),
    row("sm3tt1a", 0xce408000, "SSt"),
    row("sm3tt1b", 0xce408400, "SSt"),
    row("sm3tt2a", 0xce408800, "SSt"),
    row("sm3tt2b", 0xce408c00, "SSt"),
    row("sm4e", 0xcec08400, "SS"),
    row("sm4ekey", 0xce60c800, "SSS"),
    row("smax", Same, 0x0e206400, B | H | S),
    row("smaxp", Same, 0x0e20a400, B | H | S),
    row("smaxv", AcrossInteger, 0x0e30a800, B | H | S),
    row("smin", Same, 0x0e206c00, B | H | S),
    row("sminp", Same, 0x0e20ac00, B | H | S),
    row("sminv", AcrossInteger, 0x0e31a800, B | H | S),
    row("smlal", Long, 0x0e208000, B | H | S),
    row("smlal", LongLane, 0x0f002000, H | S),
    row("smlsl", Long, 0x0e20a000, B | H | S),
    row("smlsl", LongLane, 0x0f006000, H | S),
    row("smmla", 0x4e80a400, "SBB"),
    row("smull", Long, 0x0e20c000, B | H | S),
    row("smull", LongLane, 0x0f00a000, H | S),
    row("sqabs", Two, 0x0e207800, B | H | S | D, B | H | S | D),
    row("sqadd", Same, 0x0e200c00, B | H | S | D, B | H | S | D),
    row("sqdmlal", Long, 0x0e209000, H | S, H | S),
    row("sqdmlal", LongLane, 0x0f003000, H | S, H | S),
    row("sqdmlsl", Long, 0x0e20b000, H | S, H | S),
    row("sqdmlsl", LongLane, 0x0f007000, H | S, H | S),
    row("sqdmulh", Same, 0x0e20b400, H | S, H | S),
    row("sqdmulh", Lane, 0x0f00c000, H | S, H | S),
    row("sqdmull", Long, 0x0e20d000, H | S, H | S),
    row("sqdmull", LongLane, 0x0f00b000, H | S, H | S),
    row("sqneg", Two, 0x2e207800, B | H | S | D, B | H | S | D),
    row("sqrdmlah", Same, 0x2e008400, H | S, H | S),
    row("sqrdmlah", Lane, 0x2f00d000, H | S, H | S),
    row("sqrdmlsh", Same, 0x2e008c00, H | S, H | S),
    row("sqrdmlsh", Lane, 0x2f00f000, H | S, H | S),
    row("sqrdmulh", Same, 0x2e20b400, H | S, H | S),
    row("sqrdmulh", Lane, 0x0f00d000, H | S, H | S),
    row("sqrshl", Same, 0x0e205c00, B | H | S | D, B | H | S | D),
    row("sqrshrn", NarrowRight, 0x0f009c00, B | H | S, B | H | S),
    row("sqrshrun", NarrowRight, 0x2f008c00, B | H | S, B | H | S),
    row("sqshl", Same, 0x0e204c00, B | H | S | D, B | H | S | D),
    row("sqshl", Left, 0x0f007400, B | H | S | D, B | H | S | D),
    row("sqshlu", Left, 0x2f006400, B | H | S | D, B | H | S | D),
    row("sqshrn", NarrowRight, 0x0f009400, B | H | S, B | H | S),
    row("sqshrun", NarrowRight, 0x2f008400, B | H | S, B | H | S),
    row("sqsub", Same, 0x0e202c00, B | H | S | D, B | H | S | D),
    row("sqxtn", Narrow, 0x0e214800, B | H | S, B | H | S),
    row("sqxtun", Narrow, 0x2e212800, B | H | S, B | H | S),
    row("srhadd", Same, 0x0e201400, B | H | S),
    row("sri", Right, 0x2f004400, B | H | S | D, D),
    row("srshl", Same, 0x0e205400, B | H | S | D, D),
    row("srshr", Right, 0x0f002400, B | H | S | D, D),
    row("srsra", Right, 0x0f003400, B | H | S | D, D),
    row("sshl", Same, 0x0e204400, B | H | S | D, D),
    row("sshll", LongLeft, 0x0f00a400, B | H | S),
    row("sshr", Right, 0x0f000400, B | H | S | D, D),
    row("ssra", Right, 0x0f001400, B | H | S | D, D),
    row("ssubl", Long, 0x0e202000, B | H | S),
    row("ssubw", Wide, 0x0e203000, B | H | S),
    row("subhn", High, 0x0e206000, B | H | S),
    row("sudot", 0x0f00f000, "sbg"),
    row("suqadd", Two, 0x0e203800, B | H | S | D, B | H | S | D),
    row("sxtl", Extend, 0x0f00a400, B | H | S),
    row("trn1", Same, 0x0e002800, B | H | S | D),
    row("trn2", Same, 0x0e006800, B | H | S | D),
    row("uaba", Same, 0x2e207c00, B | H | S),
    row("uabal", Long, 0x2e205000, B | H | S),
    row("uabd", Same, 0x2e207400, B | H | S),
    row("uabdl", Long, 0x2e207000, B | H | S),
    row("uadalp", PairsLong, 0x2e206800, B | H | S),
    row("uaddl", Long, 0x2e200000, B | H | S),
    row("uaddlp", PairsLong, 0x2e202800, B | H | S),
    row("uaddlv", AcrossLong, 0x2e303800, B | H | S),
    row("uaddw", Wide, 0x2e201000, B | H | S),
    row("ucvtf", FloatTwo, 0x2e21d800, H | S | D, H | S | D),
    row("ucvtf", Right, 0x2f00e400, H | S | D, H | S | D),
    row("udot", 0x2e809400, "sbb"),
    row("udot", 0x2f80e000, "sbg"),
    row("uhadd", Same, 0x2e200400, B | H | S),
    row("uhsub", Same, 0x2e202400, B | H | S),
    row("umax", Same, 0x2e206400, B | H | S),
    row("umaxp", Same, 0x2e20a400, B | H | S),
    row("umaxv", AcrossInteger, 0x2e30a800, B | H | S),
    row("umin", Same, 0x2e206c00, B | H | S),
    row("uminp", Same, 0x2e20ac00, B | H | S),
    row("uminv", AcrossInteger, 0x2e31a800, B | H | S),
    row("umlal", Long, 0x2e208000, B | H | S),
    row("umlal", LongLane, 0x2f002000, H | S),
    row("umlsl", Long, 0x2e20a000, B | H | S),
    row("umlsl", LongLane, 0x2f006000, H | S),
    row("ummla", 0x6e80a400, "SBB"),
    row("umull", Long, 0x2e20c000, B | H | S),
    row("umull", LongLane, 0x2f00a000, H | S),
    row("uqadd", Same, 0x2e200c00, B | H | S | D, B | H | S | D),
    row("uqrshl", Same, 0x2e205c00, B | H | S | D, B | H | S | D),
    row("uqrshrn", NarrowRight, 0x2f009c00, B | H | S, B | H | S),
    row("uqshl", Same, 0x2e204c00, B | H | S | D, B | H | S | D),
    row("uqshl", Left, 0x2f007400, B | H | S | D, B | H | S | D),
    row("uqshrn", NarrowRight, 0x2f009400, B | H | S, B | H | S),
    row("uqsub", Same, 0x2e202c00, B | H | S | D, B | H | S | D),
    row("uqxtn", Narrow, 0x2e214800, B | H | S, B | H | S),
    row("urecpe", 0x0ea1c800, "ss"),
    row("urhadd", Same, 0x2e201400, B | H | S),
    row("urshl", Same, 0x2e205400, B | H | S | D, D),
    row("urshr", Right, 0x2f002400, B | H | S | D, D),
    row("ursqrte", 0x2ea1c800, "ss"),
    row("ursra", Right, 0x2f003400, B | H | S | D, D),
    row("usdot", 0x0e809c00, "sbb"),
    row("usdot", 0x0f80f000, "sbg"),
    row("ushl", Same, 0x2e204400, B | H | S | D, D),
    row("ushll", LongLeft, 0x2f00a400, B | H | S),
    row("ushr", Right, 0x2f000400, B | H | S | D, D),
    row("usmmla", 0x4e80ac00, "SBB"),
    row("usqadd", Two, 0x2e203800, B | H | S | D, B | H | S | D),
    row("usra", Right, 0x2f001400, B | H | S | D, D),
    row("usubl", Long, 0x2e202000, B | H | S),
    row("usubw", Wide, 0x2e203000, B | H | S),
    row("uxtl", Extend, 0x2f00a400, B | H | S),
    row("uzp1", Same, 0x0e001800, B | H | S | D),
    row("uzp2", Same, 0x0e005800, B | H | S | D),
    row("xar", 0xce800000, "DDDi"),
    row("xtn", Narrow, 0x0e212800, B | H | S),
    row("zip1", Same, 0x0e003800, B | H | S | D),
    row("zip2", Same, 0x0e007800, B | H | S | D),
});

/* a register operand: its element's size as log2 of the bytes, or -1 */
struct Shape {
    int size = -1;
    unsigned full = 0;   /* 16 bytes */
    bool scalar = false; /* a b, h, s or d register */
};

Shape shape_of(const A64Op &o)
{
    if (o.kind == A64oReg) {
        switch (o.cls) {
        case A64B:
            return {.size = 0, .scalar = true};
        case A64H:
            return {.size = 1, .scalar = true};
        case A64S:
            return {.size = 2, .scalar = true};
        case A64D:
            return {.size = 3, .scalar = true};
        default:
            return {};
        }
    }
    if (o.kind != A64oVreg)
        return {};
    switch (o.arr) {
    case A648b:
        return {.size = 0};
    case A6416b:
        return {.size = 0, .full = 1};
    case A644h:
        return {.size = 1};
    case A648h:
        return {.size = 1, .full = 1};
    case A642s:
        return {.size = 2};
    case A644s:
        return {.size = 2, .full = 1};
    case A641d:
        return {.size = 3};
    case A642d:
        return {.size = 3, .full = 1};
    default:
        return {};
    }
}

bool same(const Shape &a, const Shape &b)
{
    return a.size == b.size && a.full == b.full && a.scalar == b.scalar;
}

/* `wide` is `narrow` with elements twice as wide: in a full register, or both scalars */
bool widens(const Shape &narrow, const Shape &wide)
{
    return wide.size == narrow.size + 1 && wide.scalar == narrow.scalar &&
           (wide.scalar || wide.full);
}

bool is_zero(const A64Op &o)
{
    return (o.kind == A64oFimm && o.fimm == 0) ||
           (o.kind == A64oImm && !o.hassym && !o.imm);
}

/* the size field of a floating-point form: half precision has another class, with other fixed bits */
uint32_t float_size(uint32_t word, int size, bool two)
{
    if (size == 1 && two)
        return (word & ~(0x3fu << 17)) | 0x3cu << 17;
    if (size == 1)
        return (word & ~0x0020c000u) | 0x00400000u;
    return word | static_cast<uint32_t>(size == 3) << 22;
}

/* `v.t[lane]` of elements of this size; false: another operand */
bool lane_encode(const A64Op &o, int size, uint32_t *word)
{
    const unsigned lane = o.idx;
    if (o.kind != A64oVelem || o.arr != A64Elb + size || size < 1 ||
        lane >= 16u >> size || (size == 1 && o.reg > 15))
        return false;
    if (size == 1)
        *word |= (lane >> 2) << 11 | (lane & 3) << 20;
    else if (size == 2)
        *word |= (lane >> 1) << 11 | (lane & 1) << 21;
    else
        *word |= lane << 11;
    *word |= static_cast<uint32_t>(o.reg) << 16;
    return true;
}

/* of the letter of an element: log2 of its bytes */
int size_of(char letter)
{
    switch (letter | 32) {
    case 'b':
        return 0;
    case 'h':
        return 1;
    case 's':
        return 2;
    default:
        return 3;
    }
}

/* bits 11 and 12, or 13 and 14, of a rotation by so many degrees; false: there is no such */
bool rotation_encode(const A64Op &o, unsigned shift, uint32_t *word)
{
    if (!iscimm(&o) || o.imm % 90 || o.imm < 0 || o.imm > 270)
        return false;
    *word |= static_cast<uint32_t>(o.imm / 90) << shift;
    return true;
}

/*
 * The operands of a form that has its own, a letter for each:
 *   b h s d   a vector of such elements, all of the form as long as the first
 *   B H S D   ... of 16 bytes
 *   f         ... of h, s or d, whose size is bits 22 and 23
 *   m         v.2h or v.4h: half as long;  n  v.4h
 *   2 4 8 w   the registers h, s, d and w
 *   e         v.h[0-7] of v0 to v15;  g  v.4b[0-3];  k  v.2h[0-3]
 *   c C       v.h[0-3] and v.s[0-1], a complex number;  t  v.s[0-3], its lane in bit 12
 *   r q p     a rotation: 90 or 270 in bit 12; any in bit 11; any in bit 13
 *   i         0 to 63, in bit 10
 * The registers are Rd, Rn, Rm and Ra.
 */
bool operands_encode(const Row &row, const A64Op *o, int n, uint32_t *word)
{
    if (static_cast<int>(strlen(row.operands)) != n)
        return false;
    constexpr std::array<unsigned, 4> places = {0, 5, 16, 10};
    size_t registers = 0;
    int full = -1; /* the vectors are long: not known before the first */
    for (int i = 0; i < n; i++) {
        const A64Op &one = o[i];
        const Shape shape = shape_of(one);
        const char letter = row.operands[i];
        const unsigned lane = one.idx;
        bool is_register = true, right = false;
        switch (letter) {
        case 'b':
        case 'h':
        case 's':
        case 'd':
        case 'f':
            if (full < 0)
                full = static_cast<int>(shape.full);
            right = !shape.scalar && shape.full == static_cast<unsigned>(full);
            if (letter == 'f') {
                right = right && shape.size > 0 && (shape.size < 3 || full);
                if (!i && right)
                    *word |= static_cast<uint32_t>(shape.size) << 22;
                right = right && shape.size == shape_of(o[0]).size;
            } else {
                right = right && size_of(letter) == shape.size;
            }
            break;
        case 'B':
        case 'H':
        case 'S':
        case 'D':
            right =
                !shape.scalar && shape.full && size_of(letter) == shape.size;
            break;
        case 'm':
            right = one.kind == A64oVreg && one.arr == (full ? A644h : A64El2h);
            break;
        case 'n':
            right = one.kind == A64oVreg && one.arr == A644h;
            break;
        case '2':
        case '4':
        case '8':
            right = shape.scalar && 1 << shape.size == letter - '0';
            break;
        case 'w':
            right = one.kind == A64oReg && one.cls == A64W;
            break;
        case 'e':
            right = lane_encode(one, 1, word);
            is_register = false; /* (it is in the word) */
            break;
        case 'g':
        case 'k':
        case 'c':
            right = one.kind == A64oVelem && lane < 4;
            if (letter == 'g')
                right = right && one.arr == A64El4b;
            else if (letter == 'k')
                right = right && one.arr == A64El2h;
            else
                right = right && one.arr == A64Elh;
            *word |= (lane >> 1) << 11 | (lane & 1) << 21;
            break;
        case 't':
            right = one.kind == A64oVelem && one.arr == A64Els && lane < 4;
            *word |= lane << 12;
            break;
        case 'C':
            right = one.kind == A64oVelem && one.arr == A64Els && lane < 2;
            *word |= lane << 11;
            break;
        case 'r':
            right = iscimm(&one) && (one.imm == 90 || one.imm == 270);
            *word |= static_cast<uint32_t>(one.imm == 270) << 12;
            is_register = false;
            break;
        case 'q':
            right = rotation_encode(one, 11, word);
            is_register = false;
            break;
        case 'p':
            right = rotation_encode(one, 13, word);
            is_register = false;
            break;
        default: /* i */
            right = iscimm(&one) && one.imm >= 0 && one.imm < 64;
            *word |= static_cast<uint32_t>(one.imm & 63) << 10;
            is_register = false;
            break;
        }
        if (!right)
            return false;
        if (is_register)
            *word |= static_cast<uint32_t>(one.reg) << places[registers++];
    }
    if (full > 0)
        *word |= 1u << 30;
    return true;
}

/* how many operands a form takes, and which of them is T */
struct Layout {
    int count, narrow;
};
constexpr Layout layout_of(Form form)
{
    switch (form) {
    case Two:
    case FloatTwo:
    case Immediate:
    case Narrow:
    case FloatNarrow:
        return {.count = 2, .narrow = 0};
    case FloatWiden:
    case PairsLong:
    case Extend:
    case Pair:
    case Across:
    case AcrossInteger:
    case AcrossLong:
        return {.count = 2, .narrow = 1};
    case Long:
    case LongLane:
    case LongLeft:
    case LongWhole:
        return {.count = 3, .narrow = 1};
    case Wide:
        return {.count = 3, .narrow = 2};
    default:
        return {.count = 3, .narrow = 0};
    }
}

/* the instruction, if the operands are this form's: 0; 1: they are not; -1: they are, but not right */
int row_encode(Ctx *c, const Row &row, bool upper)
{
    const A64Op *o = c->op;
    uint32_t word = row.word;
    if (row.form == Operands) {
        if (upper || !operands_encode(row, o, c->n, &word))
            return 1;
        *c->out = word;
        return 0;
    }
    const Layout layout = layout_of(row.form);
    if (c->n != layout.count)
        return 1;
    const Shape t = shape_of(o[layout.narrow]);
    const Shape first = shape_of(o[0]), second = shape_of(o[1]);
    if (t.size < 0 || !((t.scalar ? row.scalars : row.sizes) >> t.size & 1))
        return 1;
    if (t.size == 3 && !t.scalar && !t.full)
        return 1; /* (one doubleword is the scalar form) */
    if (t.scalar)
        word |= 0x50000000u;
    word |= t.full << 30;
    const uint32_t size = static_cast<uint32_t>(t.size) << 22;
    const int64_t bits = 8 << t.size;

    bool halves = false; /* one side has T in half a register */
    switch (row.form) {
    case Same:
        if (!same(t, second) || !same(t, shape_of(o[2])))
            return 1;
        word |= size | static_cast<uint32_t>(o[2].reg) << 16;
        break;
    case FloatSame:
        if (!same(t, second) || !same(t, shape_of(o[2])))
            return 1;
        word = float_size(word, t.size, false) | static_cast<uint32_t>(o[2].reg)
                                                     << 16;
        break;
    case Two:
        if (!same(t, second))
            return 1;
        word |= size;
        break;
    case FloatTwo:
        if (!same(t, second))
            return 1;
        word = float_size(word, t.size, true);
        break;
    case Zero:
        if (!same(t, second) || !is_zero(o[2]))
            return 1;
        word |= size;
        break;
    case FloatZero:
        if (!same(t, second) || !is_zero(o[2]))
            return 1;
        word = float_size(word, t.size, true);
        break;
    case Right:
    case Left: {
        if (!same(t, second) || !iscimm(&o[2]))
            return 1;
        const bool right = row.form == Right;
        const int lowest = right ? 1 : 0;
        if (o[2].imm < lowest || o[2].imm >= bits + lowest) {
            *c->err = "immediate out of range";
            return -1;
        }
        word |=
            static_cast<uint32_t>(right ? 2 * bits - o[2].imm : bits + o[2].imm)
            << 16;
        break;
    }
    case Lane:
    case FloatLane:
        if (!same(t, second) || !lane_encode(o[2], t.size, &word))
            return 1;
        if (row.form == Lane)
            word |= size;
        else if (t.size > 1)
            word |= 1u << 23 | static_cast<uint32_t>(t.size == 3) << 22;
        break;
    case Long:
        if (!same(t, shape_of(o[2])) || !widens(t, first))
            return 1;
        word |= size | static_cast<uint32_t>(o[2].reg) << 16;
        halves = true;
        break;
    case Wide:
        if (!same(first, second) || !widens(t, first))
            return 1;
        word |= size | static_cast<uint32_t>(o[2].reg) << 16;
        halves = true;
        break;
    case High:
        if (!same(second, shape_of(o[2])) || !widens(t, second))
            return 1;
        word |= size | static_cast<uint32_t>(o[2].reg) << 16;
        halves = true;
        break;
    case LongLane:
        if (!widens(t, first) || !lane_encode(o[2], t.size, &word))
            return 1;
        word |= size;
        halves = true;
        break;
    case Narrow:
        if (!widens(t, second))
            return 1;
        word |= size;
        halves = true;
        break;
    case FloatNarrow:
    case FloatWiden:
        if (!widens(t, row.form == FloatNarrow ? second : first))
            return 1;
        word |= static_cast<uint32_t>(t.size - 1) << 22;
        halves = true;
        break;
    case PairsLong:
        if (first.size != t.size + 1 || first.full != t.full || first.scalar)
            return 1;
        word |= size;
        break;
    case NarrowRight:
        if (!widens(t, second) || !iscimm(&o[2]))
            return 1;
        if (o[2].imm < 1 || o[2].imm > bits) {
            *c->err = "immediate out of range";
            return -1;
        }
        word |= static_cast<uint32_t>(2 * bits - o[2].imm) << 16;
        halves = true;
        break;
    case LongLeft:
    case Extend: {
        int64_t shift = 0;
        if (row.form == LongLeft) {
            if (!iscimm(&o[2]))
                return 1;
            shift = o[2].imm;
        }
        if (!widens(t, first))
            return 1;
        if (shift < 0 || shift >= bits) {
            *c->err = "immediate out of range";
            return -1;
        }
        word |= static_cast<uint32_t>(bits + shift) << 16;
        halves = true;
        break;
    }
    case LongWhole:
        if (!widens(t, first) || !iscimm(&o[2]) || o[2].imm != bits)
            return 1;
        word |= size;
        halves = true;
        break;
    case Pair:
        if (!first.scalar || first.size != t.size ||
            t.full != static_cast<unsigned>(t.size == 3))
            return 1;
        word |= 1u << 30 | static_cast<uint32_t>(t.size == 3) << 22;
        break;
    case Across:
        /* (single precision has U set, half precision not) */
        if (!first.scalar || first.size != t.size || (t.size == 2 && !t.full))
            return 1;
        word |= static_cast<uint32_t>(t.size == 2) << 29;
        break;
    case AcrossInteger:
    case AcrossLong:
        if (!first.scalar || first.size != t.size + (row.form == AcrossLong) ||
            (t.size == 2 && !t.full))
            return 1;
        word |= size;
        break;
    case Immediate: {
        unsigned number = 0;
        double value = o[1].fimm;
        if (iscimm(&o[1]))
            value = static_cast<double>(o[1].imm);
        else if (o[1].kind != A64oFimm)
            return 1;
        if (fp_imm8(value, &number)) {
            *c->err = "expected compatible register or floating-point constant";
            return -1;
        }
        word |= static_cast<uint32_t>(t.size == 3) << 29 | (number >> 5) << 16 |
                (number & 31) << 5;
        *c->out = word | o[0].reg;
        return 0;
    }
    case Operands:
        break;
    }
    /* `2` means the upper halves, and no other form has it */
    if (halves ? !t.scalar && t.full != static_cast<unsigned>(upper) : upper)
        return 1;
    *c->out = word | static_cast<uint32_t>(o[1].reg) << 5 | o[0].reg;
    return 0;
}

bool name_is(const char *name, const char *mnemonic, size_t length)
{
    for (size_t i = 0; i < length; i++)
        if (name[i] != (mnemonic[i] | 32) && name[i] != mnemonic[i])
            return false;
    return !name[length];
}

common::FixedHashIndex<1024> row_index; /* the first row of a name */
port::Once row_index_once = PORT_ONCE_INIT;

void row_index_build()
{
    const char *last = "";
    for (uint32_t i = 0; i < rows.size(); i++) {
        if (strcmp(rows[i].name, last) != 0)
            row_index.insert(common::hash_spelling_caseless(
                                 rows[i].name, strlen(rows[i].name)),
                             i);
        last = rows[i].name;
    }
}

} // namespace

int neon_insn(Ctx *c, size_t n, bool *known)
{
    port::once(&row_index_once, row_index_build);
    for (const bool upper : {false, true}) {
        if (upper && c->mn[--n] != '2')
            break;
        uint32_t at = row_index.find(
            common::hash_spelling_caseless(c->mn, n),
            [&](uint32_t i) { return name_is(rows[i].name, c->mn, n); });
        if (at == common::no_index)
            continue;
        *known = true;
        for (; at < rows.size() && name_is(rows[at].name, c->mn, n); at++) {
            const int result = row_encode(c, rows[at], upper);
            if (result <= 0)
                return result;
        }
    }
    return 1;
}

} // namespace as
