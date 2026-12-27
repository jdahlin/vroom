/* `v++ -std=c++20 link-darwin.cpp -o x` on arm64 macOS: the SDK's libc++ headers through the front end, the link by
   vlink with libc++ and libSystem (driver/link-darwin.cpp), and what the two have to agree on: exceptions, RTTI,
   thread_local objects, threads, inline variables, initializers.  Returns 0 when all of it works. */
#include <algorithm>
#include <atomic>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <variant>
#include <vector>

thread_local std::string per_thread = "tls";
inline std::vector<int> initialized{3, 1, 2};

struct Base {
    virtual ~Base() = default;
    virtual int value() const = 0;
};
struct Derived : Base {
    explicit Derived(int value) : held(value) {}
    int value() const override { return held; }
    int held;
};

static bool exceptions()
{
    std::unordered_map<int, std::string> names{{1, "one"}, {2, "two"}};
    try {
        (void)names.at(3);
        return false;
    } catch (const std::out_of_range &) {
    }
    try {
        throw std::runtime_error("boom");
    } catch (const std::exception &e) {
        return e.what() == std::string("boom");
    }
}

static bool threads()
{
    std::atomic<int> count{0};
    std::mutex lock;
    std::vector<std::string> seen;
    std::vector<std::thread> running;
    for (int i = 0; i < 4; i++)
        running.emplace_back([&] {
            per_thread += "x";
            for (int k = 0; k < 1000; k++)
                count++;
            std::lock_guard guard(lock);
            seen.push_back(per_thread);
        });
    for (std::thread &one : running)
        one.join();
    return count == 4000 && per_thread == "tls" &&
           std::ranges::count(seen, "tlsx") == 4;
}

int main()
{
    std::ranges::sort(initialized);
    if (initialized != std::vector{1, 2, 3})
        return 1;
    if (!exceptions())
        return 2;
    if (!threads())
        return 3;
    std::unique_ptr<Base> base = std::make_unique<Derived>(7);
    if (!dynamic_cast<Derived *>(base.get()) || base->value() != 7)
        return 4;
    std::variant<int, std::string> either = "text";
    if (std::visit([](auto &held) { return sizeof held; }, either) != sizeof(std::string))
        return 5;
    std::ostringstream out;
    out << 3.25 << std::hex << 255;
    if (out.str() != "3.25ff")
        return 6;
    if (std::regex_replace(std::string("a1b2"), std::regex("[0-9]"), "#") != "a#b#")
        return 7;
    if (std::format("{:>5}|{:.2f}", 42, 3.14159) != "   42|3.14")
        return 8;
    std::function<int(int)> twice = [](int x) { return x * 2; };
    return twice(21) == 42 ? 0 : 9;
}
