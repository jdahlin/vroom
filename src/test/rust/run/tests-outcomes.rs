/* rust-run-flags: --test */
/* --test: tests that succeed, or are left out (reference.attributes.testing) */
fn twice(x: i32) -> i32 { x * 2 }

#[test]
fn root_first() { assert_eq!(twice(2), 4); println!("unseen"); }

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn works() { assert_eq!(twice(3), 6); }
    #[test]
    #[should_panic]
    fn panics() { panic!("yes") }
    #[test]
    #[should_panic(expected = "out of bounds",)]
    fn panics_as_expected() { panic!("index out of bounds: {}", 1) }
    #[test]
    #[should_panic = "yes"]
    fn panics_with_text() { panic!("oh yes") }
    #[test]
    #[ignore]
    fn left_out() { panic!() }
    /* (what looks like a panic's first line is in the message) */
    #[test]
    #[should_panic(expected = "first\nthread 'x' second")]
    fn message_of_lines() { panic!("first\nthread 'x' second") }
    #[test]
    #[ignore = "too slow"]
    #[ignore = "the first counts"]
    fn slow() {}
    mod deeper {
        #[test]
        fn works() {}
    }
    #[cfg(not(test))]
    #[test]
    fn not_there() { nothing }
    fn helper() {
        /* (nothing names it: it is not run) */
        #[test]
        fn inner() { panic!() }
    }
}

fn main() { println!("not run"); }
