// more combinations of alternatives than a guard is tried for
fn main() {
    let t = (1, 1, 1);
    match (t, t, t) {
        ((1 | _, 1 | _, 1 | _), (1 | _, 1 | _, 1 | _), (1 | _, 1 | _, 1 | _)) if false => {}
        _ => {}
    }
}
