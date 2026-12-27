// an assignment to a pattern that may not match
fn main() {
    let mut a = 1;
    Some(a) = Some(2);
    (_, Ok(a)) = (1, Ok::<i32, i32>(3));
}
