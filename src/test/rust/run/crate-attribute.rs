/* rust-run-flags: -Zcrate-attr=crate_name="given" -Zcrate-attr=deny(unused_variables,unreachable_patterns) */
/* The attributes that -Zcrate-attr gives, lints that have nothing to say, and defaults
   that need not be what a type asks of its parameters */
trait Marker {}
struct Two<T, U>(T, U);
impl Marker for Two<i32, i32> {}
#[allow(dead_code)]
struct Together<T = u32, U = i32>(T, U)
where
    Two<T, U>: Marker;
#[allow(dead_code)]
struct Projected<A, T = <A as Iterator>::Item>(A, T);

enum One {
    A,
}

fn matched(x: One, y: u32) -> u32 {
    match x {
        One::A => {}
    }
    match y {
        _ => 1,
    }
}

fn either(x: (u32, u32)) -> u32 {
    match x {
        (a, _) | (_, a) if a > 10 => a,
        _ => 0,
    }
}

fn main() {
    println!("{} {} {}", module_path!(), matched(One::A, 2), either((3, 42)));
}
