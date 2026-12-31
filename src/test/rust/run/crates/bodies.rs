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
            static COUNT: AtomicU32 = AtomicU32::new($step);
            use std::sync::atomic::{AtomicU32, Ordering};
            struct Step;
            impl Voice for Step {
                fn voice(&self) -> u32 {
                    $step
                }
            }
            COUNT.fetch_add(Step.voice(), Ordering::Relaxed)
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

pub fn boxed(value: u32) -> Box<dyn Voice> {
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
    Box::new(kind)
}

pub fn nested<T: Into<u32>>(value: T) -> u32 {
    trait Add {
        fn add(self) -> u32;
    }
    impl<T: Into<u32>> Add for T {
        fn add(self) -> u32 {
            fn one() -> u32 {
                type Number = u32;
                const ONE: Number = 1;
                ONE
            }
            self.into() + one()
        }
    }
    value.add()
}
