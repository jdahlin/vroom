// what late-bodies.rs uses: functions with items of their own
pub trait Voice {
    fn voice(&self) -> u32;
    fn both(&self) -> u32 {
        const TWICE: u32 = 2;
        self.voice() * TWICE
    }
}

pub struct Outside(pub u32);

/* an item that is in the crate, whatever has a call of the function */
pub fn never_called() {
    impl Voice for Outside {
        fn voice(&self) -> u32 {
            self.0
        }
    }
}

/* the same place gives each a type and a counter */
macro_rules! counters {
    ($($name:ident: $step:expr,)*) => {
        $(pub fn $name() -> u32 {
            static mut COUNT: u32 = 0;
            use self::Voice as Speaks;
            struct Step;
            impl Speaks for Step {
                fn voice(&self) -> u32 {
                    $step
                }
            }
            unsafe {
                COUNT += Step.voice();
                COUNT
            }
        })*
    };
}

counters! {
    ones: 1,
    tens: 10,
}

macro_rules! table {
    ($name:ident = $($value:expr),*) => {
        const $name: &[u32] = &[$($value),*];
    };
}

pub fn looked_up(at: usize) -> u32 {
    table!(TABLE = 3, 1, 4, 1, 5);
    fn within(at: usize) -> usize {
        use self::inner_name as length;
        at % length()
    }
    TABLE[within(at)]
}

fn inner_name() -> usize {
    5
}

pub fn heard(value: u32, by: fn(&dyn Voice) -> u32) -> u32 {
    #[derive(Clone, PartialEq, Debug)]
    enum Kind {
        Small(u32),
        Large,
    }
    impl Voice for Kind {
        fn voice(&self) -> u32 {
            match self {
                Kind::Small(n) => *n,
                Kind::Large => 100,
            }
        }
    }
    let kind = if value < 10 { Kind::Small(value) } else { Kind::Large };
    assert_eq!(kind.clone(), kind);
    by(&kind)
}

pub fn nested<T: Voice>(value: T) -> u32 {
    trait Add {
        fn add(self) -> u32;
    }
    impl<T: Voice> Add for T {
        fn add(self) -> u32 {
            fn one() -> u32 {
                type Number = u32;
                const ONE: Number = 1;
                ONE
            }
            self.voice() + one()
        }
    }
    value.add()
}

/* values that are long enough to be read when they are used */
pub const PRIMES: [u32; 8] = [2, 3, 5, 7, 11, 13, 17, 19];
pub const LENGTH: usize = (1 + 2 + 3 + 4) * 2 - (5 + 6) + 1;
pub static WORDS: &[(&str, u32)] = &[("one", 1), ("two", 2), ("three", 3)];
pub const LOWEST: u32 = {
    const fn least(of: &[u32]) -> u32 {
        struct Found(u32);
        let mut found = Found(of[0]);
        let mut at = 1;
        while at < of.len() {
            if of[at] < found.0 {
                found = Found(of[at]);
            }
            at += 1;
        }
        found.0
    }
    least(&PRIMES) + least(&[9, 8, 7, 8, 9])
};
pub trait Sized2 {
    const SIZE: usize = 1 + 1 + 1 + 1 + 1 + 1;
    const NAMES: &'static [&'static str];
}
impl Sized2 for Outside {
    const NAMES: &'static [&'static str] = &["a", "b", "c", "d", "e"];
}
impl<T> Sized2 for [T; 2] {
    const SIZE: usize = 2 * core::mem::size_of::<T>() + 1 + 1;
    const NAMES: &'static [&'static str] = &["f", "g", "h", "i", "j"];
}
macro_rules! totals {
    ($($name:ident)*) => {
        $(pub static $name: fn(u32) -> u32 = {
            static mut TOTAL: u32 = 0;
            fn add(n: u32) -> u32 {
                unsafe {
                    TOTAL += n;
                    TOTAL
                }
            }
            add
        };)*
    };
}
totals! { LEFT RIGHT }
