// what `..` cannot be in the pattern to the left of an assignment
struct S {
    a: i32,
    b: i32,
}

fn main() {
    let (mut a, mut b) = (1, 2);
    (a, .., b, ..) = (1, 2, 3);
    [.., a, ..] = [1, 2, 3];
    S { a, ..S { a: 1, b: 2 } } = S { a: 3, b: 4 };
}
