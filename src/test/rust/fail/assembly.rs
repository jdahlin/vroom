/* rust-fail-flags: --edition=2024 --target=x86_64-unknown-linux-gnu */
// what the macros' own syntax and options ask for
use std::arch::{asm, global_asm, naked_asm};

fn operands(x: u64) {
    let y: u64;
    let mut z: u64 = 0;
    unsafe {
        asm!("{}");
        asm!("{}", in(reg) x, in(reg) x);
        asm!("{a}", b = in(reg) x);
        asm!("{:z}", in(reg) x);
        asm!("", in("rbx") x);
        asm!("", in("eax") x, in("rax") x);
        asm!("{}", in(nothing) x);
        asm!("", out("rsp") _);
        asm!("{}", out(reg) y, options(noreturn));
        asm!("", options(pure, nomem));
        asm!("", options(nomem, nomem));
        asm!("{}", out(reg) z, clobber_abi("C"));
        asm!("", clobber_abi("no"));
        asm!(x);
    }
}

global_asm!("{}", in(reg) 1);

#[unsafe(naked)]
#[inline]
extern "C" fn is_inline() {
    naked_asm!("ret");
}

fn main() {}
