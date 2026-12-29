// A `use` is seen through a glob only where its visibility lets it: another
// module's private one, of a macro too, does not hide the prelude's.
macro_rules! never {
    ($($any:tt)*) => {
        compile_error!("the private name was found")
    };
}
pub(crate) use never;

mod first {
    #[allow(unused_imports)]
    use crate::never as assert_eq;
    pub fn one() -> i32 {
        1
    }
    pub mod inside {
        #[allow(unused_imports)]
        pub(super) use std::write as formatted;
    }
}

mod second {
    use crate::first::*;
    pub fn check() {
        assert_eq!(one(), 1);
        println!("{}", one());
    }
}

mod third {
    mod held {
        pub(in crate::third) use std::stringify as spelled;
    }
    use held::*;
    pub fn check() {
        println!("{}", spelled!(a + b));
    }
}

fn main() {
    second::check();
    third::check();
}
