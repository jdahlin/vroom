// process::exit writes out what println! has buffered
use std::process;
fn main() {
    print!("bye");
    process::exit(3);
}
