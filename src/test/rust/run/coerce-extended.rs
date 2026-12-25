/* rust-run-needs: std */
/* what an impl alone says a Vec has is known where a reference to it is
   coerced */
fn show(text: &str) { print!("{text} "); }
fn main() {
    let mut names = Vec::new();
    names.extend("one two three".split(' ').take(2));
    for name in names.iter().rev() { show(name); }
    let first = names.iter().next().unwrap();
    show(first);
    let all: &[_] = &names;
    let last = &all[1];
    show(last);
    println!("{}", last.len());
}
