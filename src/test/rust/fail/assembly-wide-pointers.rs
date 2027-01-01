/* ... which the feature does not change */
#![feature(asm_const_ptr)]
use std::arch::asm;

fn main() {
    unsafe {
        asm!("/* {} */", const "wide");
    }
}
