/* What a type's `where` says, its derived impls say too. */
use std::fmt::Debug;

trait Named {
    const NAME: &'static str;
}
impl Named for u8 {
    const NAME: &'static str = "u8";
}

#[derive(Default, Clone, Debug, PartialEq)]
struct Kept<T>
where
    T: Named,
    [T; 2]: Debug,
{
    value: T,
}

#[derive(Default, Debug)]
struct Pair<T, U: Named>(T, U)
where
    T: Named + Copy;

fn main() {
    let kept = Kept::<u8>::default();
    assert_eq!(kept.clone(), Kept { value: 0 });
    println!("{:?} {:?} {}", kept, Pair::<u8, u8>::default(), u8::NAME);
}
