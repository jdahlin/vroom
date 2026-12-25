// where one arm is a *mut T and another a *const T, both are a *const T
fn is_three(n: i32) -> bool {
    n == 3
}

fn main() {
    let c = is_three(3);
    let (mut a, b) = (1, 2);
    let (m, k): (*mut i32, *const i32) = (&mut a, &b);
    let p = if c { m } else { k };
    let q = match a {
        5 => m,
        6 => k,
        _ => m,
    };
    let r = if c { k } else { m };
    println!("{} {} {}", unsafe { *p }, unsafe { *q }, unsafe { *r });
}
