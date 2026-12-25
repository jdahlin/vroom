// attributes of the fields in a struct's pattern
struct S {
    a: u8,
    b: u8,
    c: u8,
}
struct Pair(u8, u8);

fn sum(s: &S) -> u8 {
    match s {
        S {
            #[cfg(any())]
            a: 1,
            #[cfg(all())]
            a: 2,
            ..
        } => 0,
        S {
            #[allow(unused)]
            a,
            #[cfg(all())]
            b: x,
            #[cfg(any())]
            missing,
            #[rustfmt::skip]
            c,
        } => a + x + c,
    }
}

fn main() {
    println!("{} {}", sum(&S { a: 1, b: 2, c: 3 }), sum(&S { a: 2, b: 2, c: 3 }));
    let Pair {
        #[allow(unused)]
        0: first,
        ..
    } = Pair(4, 5);
    let S { ref b, #[cfg(any())] a, .. } = S { a: 6, b: 7, c: 8 };
    println!("{first} {b}");
}
