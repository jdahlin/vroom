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

fn total(all: impl IntoIterator<Item = impl Into<u64>>) -> u64 {
    let mut sum = 0;
    for one in all {
        sum += one.into();
    }
    sum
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
    assert!(total([1u8, 2]) == 3 && total([7u32]) == 7);
    assert!(returns(1) == 9 && returns(4) == 4);
}
