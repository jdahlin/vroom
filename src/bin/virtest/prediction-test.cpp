/*
 * virtest --selftest's tests of vir::branch_chance (vir/branch-prediction.h): which way of a function's first branch is
 * guessed to be the usual one.  What the guess does to the order of the blocks is in virtest.cpp and src/test/asm-shape/.
 */
#include "prediction-test.h"
#include <array>
#include <stdint.h>
#include <stdio.h>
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
    const char *condition; /* instructions that make v2 */
    First wanted;
};

/* a function that branches on v2 */
constexpr const char *FUNCTION = R"(vir 1
target x86_64-linux
extern @empty
sig %%s0 = (int, int) -> int

func @f %%s0 {
b0:%s  brif v2, b1, b2
b1:
  br b3(3:i64)
b2:
  br b3(4:i64)
b3(v9:i64):
  ret v9
}
)";

constexpr std::array GUESSES = std::to_array<Guess>({
    {.name = "two numbers are not equal",
     .condition = R"(
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = icmp.eq v0, v1
)",
     .wanted = First::Seldom},
    {.name = "two pointers differ",
     .condition = R"(
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i32 = icmp.ne v0, v1
)",
     .wanted = First::Usually},
    {.name = "a pointer may well be a certain object",
     .condition = R"(
  v0:ptr = param 0.0
  v2:i32 = icmp.eq v0, @empty
)",
     .wanted = First::Even},
    {.name = "which of two numbers is less is not known",
     .condition = R"(
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = icmp.slt v0, v1
)",
     .wanted = First::Even},
    {.name = "a count in memory has not reached zero yet",
     .condition = R"(
  v0:ptr = param 0.0
  v1:i32 = load.4u v0
  v2:i32 = sub v1, 1
  store.4 v0, v2
)",
     .wanted = First::Usually},
});

/* 0: the guess is the one wanted; 1: not */
int guess_judge(const Guess &guess)
{
    vir::Unit unit;
    vir::ParseError error{};
    vir::Function f{};
    std::array<char, 512> text;
    const int length =
        snprintf(text.data(), text.size(), FUNCTION, guess.condition);

    vir::unit_init(&unit);
    if (!vir::parse(&unit, text.data(), static_cast<size_t>(length), &error)) {
        printf("selftest: %s: %u:%u: %s\n", guess.name, error.line, error.col,
               error.message.data());
        vir::unit_free(&unit);
        return 1;
    }
    vir::function_load(&f, &unit, 0);
    int failed = 1;
    if (vir::cfg_build(&f) && vir::dominators_build(&f)) {
        const uint32_t chance = vir::branch_chance(&f, 0);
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
