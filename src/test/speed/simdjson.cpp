// The driver of the `speed` suite's simdjson: a document parsed many times by both of its interfaces, DOM and
// on-demand, with the AVX2 kernels (never the best ones of the machine, whose instruction count would differ), NEON's on arm64.
#include "simdjson.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>

using namespace simdjson;

static uint64_t dom_sum(dom::element e)
{
    uint64_t sum = 1;
    switch (e.type()) {
    case dom::element_type::ARRAY:
        for (dom::element child : dom::array(e))
            sum = sum * 31 + dom_sum(child);
        break;
    case dom::element_type::OBJECT:
        for (dom::key_value_pair field : dom::object(e))
            sum = sum * 31 + field.key.size() + dom_sum(field.value);
        break;
    case dom::element_type::STRING:
        sum += std::string_view(e).size();
        break;
    case dom::element_type::INT64:
        sum += static_cast<uint64_t>(int64_t(e));
        break;
    default:
        break;
    }
    return sum;
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
#if defined(__aarch64__)
    const char *name = "arm64";
#else
    const char *name = "haswell";
#endif
    const implementation *kernels = get_available_implementations()[name];
    if (!kernels || !kernels->supported_by_runtime_system())
        return 3;
    get_active_implementation() = kernels;
    int rounds = atoi(argv[2]);
    padded_string json;
    if (padded_string::load(argv[1]).get(json))
        return 4;

    uint64_t sum = 0;
    dom::parser dom_parser;
    for (int i = 0; i < rounds; i++) {
        dom::element root;
        if (dom_parser.parse(json).get(root))
            return 5;
        sum += dom_sum(root);
    }
    ondemand::parser parser;
    for (int i = 0; i < rounds; i++) {
        ondemand::document document;
        if (parser.iterate(json).get(document))
            return 6;
        for (ondemand::object tweet : document["statuses"]) {
            sum += uint64_t(tweet["id"]);
            sum += std::string_view(tweet["text"]).size();
            ondemand::object user = tweet["user"];
            sum += uint64_t(user["id"]);
            sum += std::string_view(user["screen_name"]).size();
            sum += uint64_t(tweet["retweet_count"]);
        }
    }
    printf("%llu\n", static_cast<unsigned long long>(sum));
    return 0;
}
