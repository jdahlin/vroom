/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
/* A #[track_caller] closure as a function pointer, whose call tells nothing: its own
place it is (rustc's program does not run); and one that is called by a generic. */
#![feature(stmt_expr_attributes, closure_track_caller)]
use std::panic::Location;

#[track_caller]
fn line() -> u32 {
    Location::caller().line()
}

fn pointed(f: fn(u32, [u64; 20]) -> u32) -> u32 {
    f(1, [2; 20])
}

fn generic(f: impl Fn(u32, [u64; 20]) -> u32) -> u32 {
    f(1, [2; 20])
}

static POINTER: fn(u32, [u64; 20]) -> u32 = #[track_caller]
|n, l| line() + n * l[19] as u32;

fn main() {
    let f = #[track_caller]
    |n: u32, l: [u64; 20]| line() + n * l[19] as u32;
    assert!(pointed(f) == 26 + 2);
    assert!(pointed(POINTER) == 22 + 2);
    assert!(generic(f) == 18 + 2);
    assert!(f(2, [3; 20]) == 30 + 6);
}
