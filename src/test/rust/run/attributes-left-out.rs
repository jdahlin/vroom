/* rust-run-needs: std */
/* Nothing is wrong with the attributes of what cfg leaves out, and no variable
   behind a `return` is said not to need its `mut` */
#![deny(unused_mut)]

#[expect]
#[inline(sometimes)]
#[cfg(any())]
fn left_out(#[expect[]] _x: i32) {}

#[allow(unreachable_code)]
fn returns() -> i32 {
    return 1;

    let mut v = 0;
    v += 1;
    v
}

#[allow(dead_code)]
async fn takes(n: u32, ref mut v: u32, (a, mut b): (u32, u32)) -> u32 {
    *v += n;
    b += a;
    *v + b
}

fn main() {
    println!("{}", returns());
}
