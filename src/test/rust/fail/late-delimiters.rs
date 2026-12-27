// A closing delimiter that is not the innermost's closes one around it.
fn first() {
    let a = (1, [2);
}

fn second() {
    let a = 1);
}

fn main() {
