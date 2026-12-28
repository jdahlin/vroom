/* rust-run-needs: newer std */
/* What `zeroed` and `uninitialized` refuse ends the process, with a message; the
program runs itself to see it. */
#![allow(deprecated, invalid_value, dead_code)]

use std::mem;
use std::num::NonZero;
use std::process::Command;

enum Never {}

struct Holds(u8, Never);

#[repr(i32)]
enum FromOne {
    A(i32, i32) = 1,
    B(i32, i32) = 2,
}

enum Two {
    Left(i64),
    Right(i64),
}

unsafe fn refused(which: u32) {
    match which {
        0 => drop(mem::zeroed::<Never>()),
        1 => drop(mem::uninitialized::<Holds>()),
        2 => drop(mem::zeroed::<[Holds; 2]>()),
        3 => drop(mem::zeroed::<&i32>()),
        4 => drop(mem::uninitialized::<&i32>()),
        5 => drop(mem::uninitialized::<Box<u8>>()),
        6 => drop(mem::zeroed::<(u8, NonZero<u32>)>()),
        7 => drop(mem::zeroed::<FromOne>()),
        8 => drop(mem::uninitialized::<Two>()),
        9 => drop(mem::zeroed::<fn()>()),
        10 => drop(mem::uninitialized::<char>()),
        11 => drop(mem::zeroed::<*const dyn Send>()),
        _ => {}
    }
}

unsafe fn allowed() {
    mem::zeroed::<Option<&i32>>();
    mem::zeroed::<[Never; 0]>();
    mem::zeroed::<Two>();
    mem::forget(mem::zeroed::<[NonZero<u8>; 1]>());
    mem::uninitialized::<&str>();
    mem::uninitialized::<(bool, i32, *const u8)>();
    mem::uninitialized::<fn()>();
}

fn main() {
    let mut arguments = std::env::args();
    let own = arguments.next().unwrap();
    if let Some(which) = arguments.next() {
        unsafe { refused(which.parse().unwrap()) };
        return;
    }
    unsafe { allowed() };
    for which in 0..13 {
        let made = Command::new(&own).arg(which.to_string()).output().unwrap();
        let said = String::from_utf8_lossy(&made.stderr);
        let line = said.lines().find(|l| l.starts_with("attempted"));
        println!("{} {:?}", made.status.success(), line);
    }
}
