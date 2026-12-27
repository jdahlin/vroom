/* branches say the type that is asked of them together, and a derived Default
   of an enum asks nothing of its parameters */
fn one() -> u8 {
    1
}
fn two() -> u8 {
    2
}
fn called<T: Fn() -> u8>(f: T) -> u8 {
    f()
}

struct Plain;

#[derive(Default)]
enum Maybe<T> {
    #[default]
    Nothing,
    #[allow(dead_code)]
    Some(T),
}

fn main() {
    let yes = one() == 1;
    assert!(called(if yes { one } else { two }) == 1);
    assert!(called(match yes { true => two, false => one }) == 2);
    let of: _ = if yes { 3 } else { return };
    assert!(of == 3);
    assert!(match Maybe::<Plain>::default() { Maybe::Nothing => true, _ => false });
}
