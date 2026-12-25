// an assignment to a pattern that may not match, or to what cannot change
fn main() {
    let mut a = 1;
    Some(a) = Some(2);
    let c = 1;
    (a, c) = (1, 2);
    let r = &(1, 2);
    (a, r.0) = (1, 2);
}
