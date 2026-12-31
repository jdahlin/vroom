/* The bodies of another crate's functions are read when they are used, and the
   items in them with them. */
/* rust-run-flags: --extern bodies=crates/bodies.rs --extern-edition bodies=2021 */
use bodies::{Outside, Sized2, Voice};

fn main() {
    println!("{} {}", Outside(4).voice(), Outside(4).both());
    println!("{} {} {}", bodies::ones(), bodies::ones(), bodies::ones());
    println!("{} {}", bodies::tens(), bodies::tens());
    println!("{} {}", bodies::looked_up(2), bodies::looked_up(9));
    println!("{} {}", bodies::heard(7, |v| v.both()), bodies::heard(70, |v| v.voice()));
    println!("{}", bodies::nested(Outside(5)));
    let sum: [u32; bodies::LENGTH] = [bodies::PRIMES[7]; bodies::LENGTH];
    println!("{} {} {}", sum.len(), sum[9], bodies::WORDS[2].0);
    for n in [9, 10] {
        match n {
            bodies::LOWEST => println!("lowest"),
            _ => println!("other"),
        }
    }
    println!("{} {}", Outside::SIZE, <Outside as Sized2>::NAMES[4]);
    println!("{} {}", <[u16; 2]>::SIZE, <[u8; 2] as Sized2>::NAMES[1]);
    println!("{} {}", (bodies::LEFT)(1), (bodies::RIGHT)(5));
    println!("{} {}", (bodies::LEFT)(1), (bodies::RIGHT)(5));
}
