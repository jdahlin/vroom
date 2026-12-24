// One `..` is all a pattern may have.
fn main() {
    match [1, 2, 3] {
        [.., 1, ..] => {}
        _ => {}
    }
}
