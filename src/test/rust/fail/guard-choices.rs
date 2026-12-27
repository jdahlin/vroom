// more combinations of alternatives than a guard is tried for
fn main() {
    nested();
    let t = (1, 1, 1);
    match (t, t, t, t) {
        ((1 | _, 1 | _, 1 | _), (1 | _, 1 | _, 1 | _), (1 | _, 1 | _, 1 | _), (1 | _, 1 | _, 1 | _)) if false => {}
        _ => {}
    }
}

/* ... in guards of guards, each lowered again for every choice around it */
#[unsafe(no_mangle)]
fn nested() -> i32 {
    let t = (1, 1, 1, 1, 1, 1, 1);
    match t {
        (1 | _, 1 | _, 1 | _, 1 | _, 1 | _, 1 | _, 1 | _) if match t {
            (1 | _, 1 | _, 1 | _, 1 | _, 1 | _, 1 | _, 1 | _) if match t {
                (1 | _, 1 | _, 1 | _, 1 | _, 1 | _, 1 | _, 1 | _) if false => true,
                _ => false,
            } => true,
            _ => false,
        } => 1,
        _ => 2,
    }
}
