/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* what a closure takes, said by a supertrait or the object it becomes */
trait Handler: Fn(&str) -> usize {}
impl<F: Fn(&str) -> usize> Handler for F {}

trait Outer: Handler {}
impl<F: Handler> Outer for F {}

fn run(h: impl Handler) -> usize {
    h("four")
}

fn run_outer<H: Outer>(h: H) -> usize {
    h("seven")
}

fn main() {
    println!("{}", run(|s| s.len()));
    println!("{}", run_outer(|s| s.len() * 2));
    let boxed: &dyn Handler = &|s| s.trim().len();
    println!("{}", boxed("  ab "));
}
