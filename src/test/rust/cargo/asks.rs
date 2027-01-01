// a crate that calls once.rs's macro: who uses the crate has the value that it
// was compiled with, in what its object has and in what is made there
const PROCESS: u32 = once::process!();

pub fn of_object() -> u32 {
    PROCESS
}

#[inline]
pub fn of_source() -> u32 {
    PROCESS
}
