// Each access through read_volatile and write_volatile stays: a device or a signal handler sees them.
// ROW: none
// FLAGS: --crate-type=lib
// COUNT: twice: store.* volatile: 2
// COUNT: unused: load.* volatile: 1
// COUNT: whole: load.* volatile: 3
// COUNT: spin: load.* volatile: 1
use std::ptr::{read_volatile, write_volatile};

#[unsafe(no_mangle)]
pub fn twice(p: *mut u32) { unsafe { write_volatile(p, 1); write_volatile(p, 2); } }
#[unsafe(no_mangle)]
pub fn unused(p: *const u32) { unsafe { read_volatile(p); } }
#[unsafe(no_mangle)]
pub fn whole(p: *const [u64; 3]) -> u64 { unsafe { read_volatile(p)[1] } }
#[unsafe(no_mangle)]
pub fn spin(p: *const u32) { unsafe { while read_volatile(p) == 0 {} } }
