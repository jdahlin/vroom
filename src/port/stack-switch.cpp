/* stack-switch.cpp: the switch itself, for the processors that have one. */
#include "port/stack-switch.h"

#include <bit>
#include <stdint.h>

#include "common/fail.h"

namespace port
{

#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))

extern "C" void port_stack_switch(void **from, void *to);
extern "C" void port_stack_start();

#if defined(__x86_64__)
__asm__(".text\n"
        ".globl port_stack_switch\n"
        ".hidden port_stack_switch\n"
        ".type port_stack_switch, @function\n"
        "port_stack_switch:\n"
        "  pushq %rbp\n  pushq %rbx\n  pushq %r12\n"
        "  pushq %r13\n  pushq %r14\n  pushq %r15\n"
        "  movq %rsp, (%rdi)\n"
        "  movq %rsi, %rsp\n"
        "  popq %r15\n  popq %r14\n  popq %r13\n"
        "  popq %r12\n  popq %rbx\n  popq %rbp\n"
        "  ret\n"
        ".size port_stack_switch, . - port_stack_switch\n"
        ".globl port_stack_start\n"
        ".hidden port_stack_start\n"
        ".type port_stack_start, @function\n"
        "port_stack_start:\n"
        "  movq %r12, %rdi\n"
        "  callq *%rbx\n"
        "  ud2\n"
        ".size port_stack_start, . - port_stack_start\n");
constexpr size_t saved_words = 7; /* r15 r14 r13 r12 rbx rbp, the return */
constexpr size_t context_at = 3, work_at = 4, return_at = 6;
#else
__asm__(".text\n"
        ".globl port_stack_switch\n"
        ".hidden port_stack_switch\n"
        ".type port_stack_switch, %function\n"
        "port_stack_switch:\n"
        "  sub sp, sp, #176\n"
        "  stp x19, x20, [sp, #0]\n  stp x21, x22, [sp, #16]\n"
        "  stp x23, x24, [sp, #32]\n  stp x25, x26, [sp, #48]\n"
        "  stp x27, x28, [sp, #64]\n  stp x29, x30, [sp, #80]\n"
        "  stp d8, d9, [sp, #96]\n  stp d10, d11, [sp, #112]\n"
        "  stp d12, d13, [sp, #128]\n  stp d14, d15, [sp, #144]\n"
        "  mov x9, sp\n"
        "  str x9, [x0]\n"
        "  mov sp, x1\n"
        "  ldp x19, x20, [sp, #0]\n  ldp x21, x22, [sp, #16]\n"
        "  ldp x23, x24, [sp, #32]\n  ldp x25, x26, [sp, #48]\n"
        "  ldp x27, x28, [sp, #64]\n  ldp x29, x30, [sp, #80]\n"
        "  ldp d8, d9, [sp, #96]\n  ldp d10, d11, [sp, #112]\n"
        "  ldp d12, d13, [sp, #128]\n  ldp d14, d15, [sp, #144]\n"
        "  add sp, sp, #176\n"
        "  ret\n"
        ".size port_stack_switch, . - port_stack_switch\n"
        ".globl port_stack_start\n"
        ".hidden port_stack_start\n"
        ".type port_stack_start, %function\n"
        "port_stack_start:\n"
        "  mov x0, x20\n"
        "  blr x19\n"
        "  brk #1\n"
        ".size port_stack_start, . - port_stack_start\n");
constexpr size_t saved_words = 22;
constexpr size_t context_at = 1, work_at = 0, return_at = 11;
#endif

void stack_switch(StackPlace &from, const StackPlace &to)
{
    port_stack_switch(&from.stack, to.stack);
}

StackPlace stack_begin(void *low, size_t size, void (*work)(void *context),
                       void *context)
{
    /* (the start is entered with the stack as before a call) */
    const uintptr_t end =
        (std::bit_cast<uintptr_t>(low) + size) & ~uintptr_t{63};
    auto *words = std::bit_cast<uintptr_t *>(end) - 8 - saved_words;
    if (std::bit_cast<uintptr_t>(words + saved_words) & 15)
        words--;
    for (size_t i = 0; i < saved_words; i++)
        words[i] = 0;
    words[context_at] = std::bit_cast<uintptr_t>(context);
    words[work_at] = std::bit_cast<uintptr_t>(work);
    words[return_at] = std::bit_cast<uintptr_t>(&port_stack_start);
    return {.stack = words};
}

#else

void stack_switch(StackPlace & /*from*/, const StackPlace & /*to*/)
{
    common::job_fail("no stack to switch to on this host");
}

StackPlace stack_begin(void * /*low*/, size_t /*size*/,
                       void (* /*work*/)(void *context), void * /*context*/)
{
    return {};
}

#endif

} // namespace port
