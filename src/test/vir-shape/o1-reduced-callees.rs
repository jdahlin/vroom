// A chain of functions, each larger than what is inlined until it is optimized: each is optimized once,
// behind those it calls, and its caller takes in what is left, so `whole` has no call.
// ROW: none
// LEVEL: -O1
// FLAGS: --crate-type=lib
// CHECK: whole: ret
// CHECK-NOT: whole: call
fn picked(which: u32, n: u64) -> u64 {
    match which {
        0 => n * 3 + 1,
        1 => { let mut sum = 0; for i in 0..n { sum += i * i; } sum }
        2 => { let mut sum = 1; for i in 0..n { sum ^= i << 3; } sum }
        3 => { let mut sum = 2; for i in 0..n { sum |= i << 5; } sum }
        4 => { let mut sum = 3; for i in 0..n { sum += i / 7; } sum }
        _ => { let mut sum = 4; for i in 0..n { sum += i % 9; } sum }
    }
}
fn first(n: u64) -> u64 { picked(0, n) + picked(0, n + 1) }
fn second(n: u64) -> u64 { first(n) + first(n + 2) }
#[unsafe(no_mangle)]
pub fn whole(n: u64) -> u64 { second(n) + second(n + 4) }
