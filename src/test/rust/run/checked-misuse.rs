/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* rust-run-flags: -Zub-checks=yes */
/* What unsafe code gets wrong ends the program, each case in a process of its
   own: raw pointers that are null or not aligned, enums made of other bits, and
   what core's unsafe functions ask for. */
#![allow(dead_code, deref_nullptr, invalid_value, unnecessary_transmutes)]

use std::mem::transmute;
use std::process::Command;

#[repr(u16)]
#[derive(Clone, Copy)]
enum Mix {
    A,
    B(u16),
}

#[derive(Clone, Copy)]
enum Nested {
    C(Mix),
    D,
    E,
}

#[derive(Clone, Copy)]
enum Signed {
    A = -2,
    B = 1,
}

#[repr(align(8))]
struct Wide {
    part: u8,
    rest: [u32; 3],
}

struct Noise;
impl Drop for Noise {
    fn drop(&mut self) {
        eprintln!("a value dropped before the end");
    }
}

extern "C" fn panics() {
    let _noise = Noise;
    panic!("no way out");
}

/* `last` is the number of the last case, whose process is not this one's */
fn case(n: u32) {
    let numbers = [1u32, 2, 3, 4];
    let first = numbers.as_ptr();
    let mut kept = 0u32;
    unsafe {
        match n {
            0 => kept = *first.byte_add(1),
            1 => *(first.byte_add(2) as *mut u32) = 1,
            2 => kept = *&*first.byte_add(3),
            3 => kept = *std::ptr::null::<u32>(),
            4 => {
                let _unit: &() = &*std::ptr::null();
            }
            5 => {
                let _made: Nested = transmute(0x00ff_0009u32);
            }
            6 => {
                let _made: Signed = transmute(-3i8);
            }
            7 => kept = *numbers.get_unchecked(kept as usize + 9),
            8 => kept = (kept as u8).unchecked_sub(1).into(),
            9 => panics(),
            /* and what is not wrong */
            10 => {
                let _ = *first.byte_add(1);
                let _named = &raw const *std::ptr::null::<u32>();
                *std::ptr::null_mut::<()>() = ();
                let wide = first.byte_add(1) as *const Wide;
                kept = (*(&raw const (*wide).part)).into();
                kept += u32::from(*&(*wide).part);
                let made: [Nested; 4] = transmute([0u32, 0x0007_0001, 2, 3]);
                for one in made {
                    kept = kept * 10
                        + match one {
                            Nested::C(Mix::A) => 1,
                            Nested::C(Mix::B(of)) => u32::from(of),
                            Nested::D => 2,
                            Nested::E => 3,
                        };
                }
                let _signed: [Signed; 2] = transmute([-2i8, 1]);
                println!("{kept}");
                return;
            }
            _ => return,
        }
    }
    println!("case {n} went on: {kept}");
}

fn main() {
    if let Some(n) = std::env::args().nth(1) {
        case(n.parse().unwrap());
        return;
    }
    let me = std::env::current_exe().unwrap();
    for n in 0..=10 {
        let ran = Command::new(&me).arg(n.to_string()).env("RUST_BACKTRACE", "0").output().unwrap();
        print!("{n} {:?} {}", ran.status.code(), String::from_utf8(ran.stdout).unwrap());
        let said = String::from_utf8(ran.stderr).unwrap();
        for line in said.lines() {
            let is_said = ["violated", "dereference", "construct", "dropped", "cannot unwind"];
            if is_said.iter().any(|one| line.contains(one)) {
                print!("{};", line.split(" but is").next().unwrap());
            }
        }
        println!();
    }
}
