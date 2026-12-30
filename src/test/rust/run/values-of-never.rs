/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* What never is: a method of a value of type `!`, one as a boxed object, and a
   cast.  A loop's guard goes before the variables of the body it ends, and an
   argument says more of a parameter than what the call is to give does. */
use std::error::Error;
use std::sync::Mutex;

struct Noisy<'a>(&'a Mutex<Vec<u32>>);
impl Drop for Noisy<'_> {
    fn drop(&mut self) {
        println!("dropped {:?}", self.0.lock().unwrap());
    }
}

struct Both<I, O>(I, fn(I) -> O);
impl<I, O> Both<I, O> {
    fn new(input: I, function: fn(I) -> O) -> Self {
        Both(input, function)
    }
}

trait Named {
    fn name(&self) -> &'static str;
}
impl Named for ! {
    fn name(&self) -> &'static str {
        "never"
    }
}
impl Named for u8 {
    fn name(&self) -> &'static str {
        "u8"
    }
}

fn parsed<T>(fails: bool) -> Result<T, String> {
    if fails {
        Err("fails".to_string())
    } else {
        std::process::exit(3)
    }
}
fn method_of_never() -> Result<(), String> {
    let nothing = parsed(true)?;
    println!("{}", nothing.name());
    Ok(())
}
fn boxed(x: !) -> Box<dyn Error> {
    Box::new(x)
}
fn cast(x: !) -> u8 {
    x as u8
}
fn never(run: bool) {
    if run {
        let x = panic!("before {}", 1);
        x.name();
    }
}

fn last_loop() {
    let data = Mutex::new(vec![1, 2, 3]);
    for value in data.lock().unwrap().clone() {
        print!("{value} ");
    }
}
fn last_loop_in_braces() {
    let data = Mutex::new(vec![4, 5]);
    for value in { Noisy(&data).0.lock().unwrap().clone() } {
        println!("{value}");
    }
}

fn main() {
    let both: Both<_, u8> = Both::new(&7u8, |input| *input + 1);
    println!("{}", (both.1)(both.0));
    println!("{:?}", method_of_never());
    println!("{}", std::panic::catch_unwind(|| never(true)).is_err());
    let _: (fn(!) -> Box<dyn Error>, fn(!) -> u8) = (boxed, cast);
    last_loop();
    println!();
    last_loop_in_braces();
}
