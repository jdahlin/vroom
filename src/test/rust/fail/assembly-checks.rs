/* rust-fail-flags: --edition=2024 --target=x86_64-unknown-linux-gnu */
// what is known of assembly once it is part of a function
use std::arch::{asm, naked_asm};

fn labels() {
    unsafe {
        asm!("again: jmp again");
        asm!("1: jmp 1b");
        asm!("2: jmp 2b");
    }
}

fn is_safe() {
    asm!("nop");
}

fn operands(s: &str) {
    unsafe {
        asm!("{}", in(reg) s);
        asm!("{}", in(reg) 1u8);
        asm!("{}", in(xmm_reg) true);
        asm!("{}", const 1.5);
    }
}

fn outside() {
    naked_asm!("");
}

#[unsafe(naked)]
extern "C" fn has_more() {
    let _x = 1;
    naked_asm!("ret");
}

fn main() {}
