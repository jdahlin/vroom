/* rust-run-edition: 2024 */
/* rust-run-target: x86_64 */
//! `const` operands of asm! that are pointers, and one that is never read.
#![feature(asm_const_ptr)]
#![feature(never_type)]
use std::arch::{asm, global_asm};

static NUMBERS: [u32; 4] = [10, 20, 30, 40];
static COUNT: u64 = 77;

extern "C" fn seven() -> u64 {
    7
}

global_asm!(
    ".globl own_seven",
    "own_seven:",
    "jmp {}",
    const seven as extern "C" fn() -> u64,
);

unsafe extern "C" {
    fn own_seven() -> u64;
}

fn generic<const N: usize>() -> u32 {
    let v: u32;
    unsafe {
        asm!("mov {0:e}, dword ptr [rip + {1}]", out(reg) v, const &raw const NUMBERS[N]);
    }
    v
}

fn never(go: bool) -> u32 {
    if go {
        unsafe { asm!("/* {} */", in(reg) return 5) }
    }
    6
}

fn main() {
    let a: u64;
    let b: u64;
    let c: u64;
    unsafe {
        asm!("mov {}, qword ptr [rip + {}]", out(reg) a, const &COUNT);
        asm!("lea {}, [rip + {}]", out(reg) b, const &raw const NUMBERS);
        asm!("mov {}, qword ptr [rip + {}]", out(reg) c, const &1234u64);
    }
    println!("{a} {} {c}", b == &raw const NUMBERS as u64);
    println!("{} {}", generic::<0>(), generic::<3>());
    println!("{}", unsafe { own_seven() });
    println!("{} {}", never(true), never(false));
}
