// What an item in a function may not use of the function's.
struct Kept<T>(T);

impl<T> Kept<T> {
    fn of() {
        fn this(_: &Self) {}
        fn one() -> Kept<i32> {
            Self(1)
        }
        fn two() {
            Self::of();
        }
    }
}

fn generic<T, const N: usize>(given: u32) {
    struct Inner {
        a: T,
    }
    fn number() -> usize {
        N
    }
    let local = 2;
    fn captures() -> u32 {
        given + local
    }
    const LOCAL: i32 = local;
    static GIVEN: u32 = given;
    let _ = [0; local];
}

type Alias = &'static Self;
type Other = Self::Item;

fn main() {}
