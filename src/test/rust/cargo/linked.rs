fn main() {
    println!(
        "{} {} {} {}",
        shared::count(),
        between::count_there(),
        shared::twice(),
        shared::adder(5)(between::count_there()),
    );
    println!(
        "{} {} {}",
        shared::times(|n| n),
        between::times_there(),
        shared::times(|n| n + 10),
    );
    println!("{}", between::name_of(&shared::Thing));
}
