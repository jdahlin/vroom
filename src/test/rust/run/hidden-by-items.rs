/* a block's items hide the variables and parameters around it; two `impl A`
   parameters, one in the other's bounds */
#[allow(non_upper_case_globals)]
fn variables() -> i32 {
    let f = 1;
    let g = 5;
    let inside = {
        fn f() -> i32 {
            7
        }
        const g: i32 = 6;
        let sum = {
            let f = 10;
            f + g
        };
        sum + f()
    };
    let g = g + 1;
    inside * 100 + f * 10 + g
}

struct Holder<T>(T);
impl<T> Holder<T> {
    fn sized() -> usize {
        type T = u16;
        let of: T = 3;
        core::mem::size_of::<T>() + of as usize
    }
}

trait Pair {
    type Item;
    fn first(self) -> Self::Item;
}
trait Number {
    fn number(&self) -> u64;
}
impl<T> Pair for (T, T) {
    type Item = T;
    fn first(self) -> T {
        self.0
    }
}
impl Number for u8 {
    fn number(&self) -> u64 {
        *self as u64
    }
}

fn first_of(pair: impl Pair<Item = impl Number>) -> u64 {
    pair.first().number()
}

fn returns(x: u8) -> u8 {
    match x {
        1 if let true = return 9 => 0,
        _ => x,
    }
}

fn main() {
    assert!(variables() == 2316);
    assert!(Holder::<u64>::sized() == 5);
    assert!(first_of((3u8, 4u8)) == 3);
    assert!(returns(1) == 9 && returns(4) == 4);
}
