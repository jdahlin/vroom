/* The bodies of another crate's functions are read when they are used, and the
   items in them with them. */
/* rust-run-flags: --extern bodies=crates/bodies.rs --extern-edition bodies=2021 */
use bodies::{Outside, Voice};

fn main() {
    println!("{} {}", Outside(4).voice(), Outside(4).both());
    println!("{} {} {}", bodies::ones(), bodies::ones(), bodies::ones());
    println!("{} {}", bodies::tens(), bodies::tens());
    println!("{} {}", bodies::looked_up(2), bodies::looked_up(9));
    println!("{} {}", bodies::heard(7, |v| v.both()), bodies::heard(70, |v| v.voice()));
    println!("{}", bodies::nested(Outside(5)));
}
