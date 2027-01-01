/* A pointer as a `const` operand of asm! is not stable, and a wide one is none */
use std::arch::asm;

fn main() {
    unsafe {
        asm!("/* {} */", const &0);
    }
}
