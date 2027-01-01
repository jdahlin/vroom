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
    println!(
        "{} {} {} {}",
        shared::first(&shared::Thing),
        between::second_there(),
        shared::first(&shared::Thing),
        shared::second(&shared::Thing),
    );
    println!(
        "{} {} {} {}",
        shared::third(&shared::Thing),
        between::third_there(),
        shared::third(&shared::Thing),
        shared::fourth(&shared::Thing),
    );
    println!(
        "{} {} {} {} {}",
        (shared::BY_ONE)(),
        (shared::BY_TWO)(),
        between::tables_there(),
        (shared::BY_TEN)(),
        (shared::BY_FIVE)(),
    );
    println!("{}", between::name_of(&shared::Thing));
}
