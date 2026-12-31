/* The bodies of another crate's functions are read when they are used, and the
   items in them with them. */
/* rust-run-flags: --extern bodies=crates/bodies.rs --extern-edition bodies=2021 */
/* rust-run-needs: std */
use bodies::{Outside, Voice};

fn main() {
    println!("{} {}", Outside(4).voice(), Outside(4).both());
    println!("{} {} {}", bodies::ones(), bodies::ones(), bodies::ones());
    println!("{} {}", bodies::tens(), bodies::tens());
    println!("{} {}", bodies::looked_up(2), bodies::looked_up(9));
    println!("{} {}", bodies::boxed(7).both(), bodies::boxed(70).voice());
    println!("{} {}", bodies::nested(5u8), bodies::nested(6u16));
}
