/*
 * virtest --selftest's tests of vir::branch_chance (vir/branch-prediction.h): which way of a function's first branch is
 * guessed to be the usual one.  What the guess does to the order of the blocks is in virtest.cpp and src/test/asm-shape/.
 */
#include "prediction-test.h"
#include <array>
#include <stdint.h>
#include <stdio.h>
#include <string_view>
#include "vir/branch-prediction.h"

import vir;

namespace virtest
{

namespace
{

/* how often a branch goes the first of its ways */
enum class First : uint8_t { Seldom, Even, Usually };

struct Guess {
    const char *name;
    std::string_view text;
    First wanted;
};

constexpr std::array GUESSES = std::to_array<Guess>({
    {.name = "two numbers are not equal",
     .text = R"(vir 1
target x86_64-linux
sig %s0 = (int, int) -> int

func @f %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = icmp.eq v0, v1
  brif v2, b1, b2
b1:
  br b3(3:i64)
b2:
  br b3(4:i64)
b3(v9:i64):
  ret v9
}
)",
     .wanted = First::Seldom},
    {.name = "two pointers differ",
     .text = R"(vir 1
target x86_64-linux
sig %s0 = (int, int) -> int

func @f %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i32 = icmp.ne v0, v1
  brif v2, b1, b2
b1:
  br b3(3:i64)
b2:
  br b3(4:i64)
b3(v9:i64):
  ret v9
}
)",
     .wanted = First::Usually},
    {.name = "a pointer may well be a certain object",
     .text = R"(vir 1
target x86_64-linux
extern @empty
sig %s0 = (int) -> int

func @f %s0 {
b0:
  v0:ptr = param 0.0
  v1:i32 = icmp.eq v0, @empty
  brif v1, b1, b2
b1:
  br b3(3:i64)
b2:
  br b3(4:i64)
b3(v9:i64):
  ret v9
}
)",
     .wanted = First::Even},
    {.name = "two fields of three bits may well be equal",
     .text = R"(vir 1
target x86_64-linux
sig %s0 = (int, int) -> int

func @f %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i64 = and v0, 7
  v3:i64 = and v1, 7
  v4:i32 = icmp.eq v2, v3
  brif v4, b1, b2
b1:
  br b3(3:i64)
b2:
  br b3(4:i64)
b3(v9:i64):
  ret v9
}
)",
     .wanted = First::Even},
    {.name = "which of two numbers is less is not known",
     .text = R"(vir 1
target x86_64-linux
sig %s0 = (int, int) -> int

func @f %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = icmp.slt v0, v1
  brif v2, b1, b2
b1:
  br b3(3:i64)
b2:
  br b3(4:i64)
b3(v9:i64):
  ret v9
}
)",
     .wanted = First::Even},
    {.name = "two comparisons may well agree",
     .text = R"(vir 1
target x86_64-linux
sig %s0 = (int, int) -> int

func @f %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = icmp.slt v0, 9
  v3:i32 = icmp.slt v1, 9
  v4:i32 = icmp.eq v2, v3
  brif v4, b1, b2
b1:
  br b3(3:i64)
b2:
  br b3(4:i64)
b3(v9:i64):
  ret v9
}
)",
     .wanted = First::Even},
    {.name = "a constant returned beside a call",
     .text = R"(vir 1
target x86_64-linux
extern @g
extern @empty
sig %s0 = (int, int) -> int
sig %s1 = (int) -> int

func @f %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  brif v0, b1, b2
b1:
  ret 0:i64
b2:
  v2:i64 = call @g %s1 (v1)
  ret v2
}
)",
     .wanted = First::Seldom},
    {.name = "the other way round",
     .text = R"(vir 1
target x86_64-linux
extern @g
extern @empty
sig %s0 = (int, int) -> int
sig %s1 = (int) -> int

func @f %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  brif v0, b1, b2
b1:
  v2:i64 = call @g %s1 (v1)
  ret v2
b2:
  ret 0:i64
}
)",
     .wanted = First::Usually},
    {.name = "a constant returned beside work without a call",
     .text = R"(vir 1
target x86_64-linux
extern @g
extern @empty
sig %s0 = (int, int) -> int
sig %s1 = (int) -> int

func @f %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  brif v0, b1, b2
b1:
  ret 7:i64
b2:
  v2:i64 = add v0, v1
  ret v2
}
)",
     .wanted = First::Seldom},
    {.name = "an address returned",
     .text = R"(vir 1
target x86_64-linux
extern @g
extern @empty
sig %s0 = (int, int) -> int
sig %s1 = (int) -> int

func @f %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  brif v0, b1, b2
b1:
  ret @empty
b2:
  v2:i64 = call @g %s1 (v1)
  ret v2
}
)",
     .wanted = First::Seldom},
    {.name = "a constant passed to the one return",
     .text = R"(vir 1
target x86_64-linux
extern @g
extern @empty
sig %s0 = (int, int) -> int
sig %s1 = (int) -> int

func @f %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  brif v0, b1, b2
b1:
  br b3(0:i64)
b2:
  v2:i64 = call @g %s1 (v1)
  br b3(v2)
b3(v3:i64):
  ret v3
}
)",
     .wanted = First::Seldom},
    {.name = "constants on both ways say nothing of each other",
     .text = R"(vir 1
target x86_64-linux
extern @g
extern @empty
sig %s0 = (int, int) -> int
sig %s1 = (int) -> int

func @f %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  brif v0, b1, b2
b1:
  ret 0:i64
b2:
  ret 1:i64
}
)",
     .wanted = First::Even},
    /* (the rule for calls is left) */
    {.name = "every return is a constant, one behind a call",
     .text = R"(vir 1
target x86_64-linux
extern @g
sig %s0 = (int, int) -> int
sig %s1 = (int) -> int

func @f %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  brif v0, b1, b2
b1:
  ret 0:i64
b2:
  v2:i64 = call @g %s1 (v1)
  ret 1:i64
}
)",
     .wanted = First::Usually},
    {.name = "a call in front of the constant",
     .text = R"(vir 1
target x86_64-linux
extern @g
extern @empty
sig %s0 = (int, int) -> int
sig %s1 = (int) -> int

func @f %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  brif v0, b1, b2
b1:
  v2:i64 = call @g %s1 (v1)
  ret 0:i64
b2:
  v3:i64 = call @g %s1 (v0)
  ret v3
}
)",
     .wanted = First::Even},
    {.name = "a count in memory has not reached zero yet",
     .text = R"(vir 1
target x86_64-linux
sig %s0 = (int) -> int

func @f %s0 {
b0:
  v0:ptr = param 0.0
  v1:i32 = load.4u v0
  v2:i32 = sub v1, 1
  store.4 v0, v2
  brif v2, b1, b2
b1:
  br b3(3:i64)
b2:
  br b3(4:i64)
b3(v9:i64):
  ret v9
}
)",
     .wanted = First::Usually},
    {.name = "what is returned was computed",
     .text = R"(vir 1
target x86_64-linux
extern @g
extern @empty
sig %s0 = (int, int) -> int
sig %s1 = (int) -> int

func @f %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  brif v0, b1, b2
b1:
  ret v1
b2:
  ret v0
}
)",
     .wanted = First::Even},
});

/* 0: the guess is the one wanted; 1: not */
int guess_judge(const Guess &guess)
{
    vir::Unit unit;
    vir::ParseError error{};
    vir::Function f{};

    vir::unit_init(&unit);
    if (!vir::parse(&unit, guess.text.data(), guess.text.size(), &error)) {
        printf("selftest: %s: %u:%u: %s\n", guess.name, error.line, error.col,
               error.message);
        vir::unit_free(&unit);
        return 1;
    }
    vir::function_load(&f, &unit, 0);
    int failed = 1;
    if (vir::cfg_build(&f) && vir::dominators_build(&f)) {
        const uint32_t chance =
            vir::branch_chance(&f, 0, vir::returns_vary(&f));
        First got = First::Even;
        if (chance < vir::CHANCE_ONE / 2)
            got = First::Seldom;
        else if (chance > vir::CHANCE_ONE / 2)
            got = First::Usually;
        failed = got != guess.wanted;
        if (failed)
            printf("selftest: %s: the first way's chance is %u of %u\n",
                   guess.name, chance, vir::CHANCE_ONE);
    }
    vir::function_store(&unit, 0, &f);
    vir::unit_free(&unit);
    return failed;
}

} // namespace

int prediction_selftest()
{
    int failed = 0;

    for (const Guess &guess : GUESSES)
        failed += guess_judge(guess);
    return failed;
}

} // namespace virtest
