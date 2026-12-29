/* rust-run-needs: std */
/* the language's macros can be imported, too */
use concat as joined;
use env as variable;
use format_args as arguments;
use u8 as byte;
use vec as list;

fn main() {
    println!("{} {}", variable!("PATH").len() > 0, joined!("a", 1));
    println!("{:?} {} {}", list![1], 3 as byte, arguments!("{}", 1));
}
