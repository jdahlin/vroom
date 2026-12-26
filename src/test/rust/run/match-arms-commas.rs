/* An arm that ends in a block needs no comma, and one that goes on after it is
   an expression. */
/* rust-run-needs: core */
fn pick(n: i32) -> i32 {
    match n {
        0 => { 1 }
        1 => if n == 1 { 2 } else { 3 }
        2 => match n { _ => 4 }
        3 => unsafe { 5 }
        4 => { 6 }.max(7),
        -1 => { 9 }
        _ => loop { break 8 }
    }
}

fn main() {
    for n in 0..6 {
        println!("{}", pick(n));
    }
}
