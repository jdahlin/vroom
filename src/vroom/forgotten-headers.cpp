/* forgotten-headers.cpp: which header declares a name of the standard library (forgotten-headers.h). */
#include "forgotten-headers.h"

#include <algorithm>
#include <array>
#include <stdint.h>

#include "frontend/spelling.h"

namespace vroom
{

namespace
{
/* a header, and the names that only it declares of those that programs use without it, by spaces; a name that
   several declare is at the smallest of them */
struct HeaderNames {
    std::string_view header;
    std::string_view names;
};
} // namespace

static constexpr auto headers = std::to_array<HeaderNames>({
    {.header = "algorithm",
     .names =
         "all_of any_of none_of for_each for_each_n find find_if find_if_not "
         "find_end find_first_of adjacent_find count count_if mismatch equal "
         "is_permutation search search_n copy copy_n copy_if copy_backward "
         "move_backward swap_ranges iter_swap transform replace replace_if "
         "replace_copy replace_copy_if fill fill_n generate generate_n "
         "remove_if "
         "remove_copy remove_copy_if unique unique_copy reverse reverse_copy "
         "rotate rotate_copy shuffle sample is_partitioned partition "
         "stable_partition partition_copy partition_point sort stable_sort "
         "partial_sort partial_sort_copy is_sorted is_sorted_until nth_element "
         "lower_bound upper_bound equal_range binary_search merge "
         "inplace_merge "
         "includes set_union set_intersection set_difference "
         "set_symmetric_difference push_heap pop_heap make_heap sort_heap "
         "is_heap "
         "is_heap_until min max minmax min_element max_element minmax_element "
         "clamp lexicographical_compare next_permutation prev_permutation"},
    {.header = "any", .names = "any any_cast make_any bad_any_cast"},
    {.header = "array", .names = "array to_array"},
    {.header = "atomic",
     .names = "atomic atomic_ref atomic_flag atomic_bool atomic_int "
              "atomic_uint atomic_long "
              "atomic_size_t atomic_uint64_t atomic_thread_fence memory_order "
              "memory_order_relaxed memory_order_acquire memory_order_release "
              "memory_order_acq_rel memory_order_seq_cst"},
    {.header = "barrier", .names = "barrier"},
    {.header = "bit",
     .names = "bit_cast endian popcount countl_zero countr_zero countl_one "
              "countr_one bit_ceil bit_floor bit_width has_single_bit rotl "
              "rotr byteswap"},
    {.header = "bitset", .names = "bitset"},
    {.header = "cfloat",
     .names = "FLT_MAX FLT_MIN FLT_EPSILON DBL_MAX DBL_MIN DBL_EPSILON DBL_DIG "
              "LDBL_MAX"},
    {.header = "charconv",
     .names =
         "to_chars from_chars chars_format to_chars_result from_chars_result"},
    {.header = "chrono", .names = "chrono"},
    {.header = "climits",
     .names = "CHAR_BIT CHAR_MAX SCHAR_MAX UCHAR_MAX SHRT_MAX USHRT_MAX "
              "INT_MAX INT_MIN UINT_MAX LONG_MAX LONG_MIN ULONG_MAX LLONG_MAX "
              "LLONG_MIN ULLONG_MAX"},
    {.header = "cmath", .names = "lerp"},
    {.header = "complex", .names = "complex polar"},
    {.header = "concepts",
     .names =
         "same_as derived_from convertible_to integral signed_integral "
         "unsigned_integral floating_point equality_comparable totally_ordered "
         "movable copyable semiregular regular invocable predicate"},
    {.header = "condition_variable",
     .names = "condition_variable condition_variable_any cv_status"},
    {.header = "coroutine",
     .names = "coroutine_handle coroutine_traits suspend_always suspend_never "
              "noop_coroutine noop_coroutine_handle"},
    {.header = "cstddef", .names = "byte to_integer max_align_t"},
    {.header = "cstdint",
     .names = "PTRDIFF_MAX SIZE_MAX INT8_MAX INT16_MAX INT32_MAX INT64_MAX "
              "UINT8_MAX UINT16_MAX UINT32_MAX UINT64_MAX INT32_MIN INT64_MIN "
              "INTPTR_MAX UINTPTR_MAX INTMAX_MAX UINTMAX_MAX"},
    /* (C's table has none that takes a va_list) */
    {.header = "cstdio",
     .names = "vfprintf vfscanf vprintf vscanf vsnprintf vsprintf vsscanf"},
    {.header = "ctime", .names = "tm"},
    {.header = "deque", .names = "deque"},
    {.header = "exception",
     .names = "exception exception_ptr current_exception rethrow_exception "
              "make_exception_ptr terminate uncaught_exceptions bad_exception "
              "nested_exception throw_with_nested rethrow_if_nested"},
    {.header = "execution",
     .names = "execution is_execution_policy is_execution_policy_v"},
    {.header = "filesystem", .names = "filesystem"},
    {.header = "format",
     .names = "format format_to format_to_n formatted_size vformat vformat_to "
              "formatter format_error format_string wformat_string "
              "format_context format_parse_context make_format_args "
              "format_args"},
    {.header = "forward_list", .names = "forward_list"},
    {.header = "fstream",
     .names = "ifstream ofstream fstream filebuf basic_ifstream "
              "basic_ofstream basic_fstream basic_filebuf wifstream "
              "wofstream"},
    {.header = "functional",
     .names =
         "function bind mem_fn not_fn ref cref reference_wrapper plus minus "
         "multiplies divides modulus negate equal_to not_equal_to greater less "
         "greater_equal less_equal logical_and logical_or logical_not bit_and "
         "bit_or bit_xor invoke placeholders bad_function_call identity"},
    {.header = "future",
     .names = "future shared_future promise packaged_task async launch "
              "future_status future_error future_errc future_category"},
    {.header = "initializer_list", .names = "initializer_list"},
    {.header = "iomanip",
     .names =
         "setw setprecision setfill setbase setiosflags resetiosflags quoted "
         "put_time get_time"},
    {.header = "ios",
     .names =
         "ios ios_base hex dec oct fixed scientific hexfloat defaultfloat "
         "boolalpha noboolalpha showbase noshowbase showpoint noshowpoint "
         "showpos "
         "noshowpos skipws noskipws uppercase nouppercase left right internal "
         "streampos"},
    {.header = "iostream",
     .names = "cin cout cerr clog wcin wcout wcerr wclog"},
    {.header = "istream",
     .names = "istream iostream basic_istream basic_iostream ws wistream"},
    {.header = "iterator",
     .names = "input_iterator output_iterator forward_iterator "
              "bidirectional_iterator random_access_iterator "
              "contiguous_iterator input_or_output_iterator sentinel_for "
              "sized_sentinel_for default_sentinel default_sentinel_t "
              "iter_value_t iter_reference_t iter_difference_t "
              "counted_iterator common_iterator iterator_traits advance "
              "distance next prev reverse_iterator "
              "make_reverse_iterator back_inserter front_inserter inserter "
              "back_insert_iterator move_iterator make_move_iterator "
              "istream_iterator "
              "ostream_iterator istreambuf_iterator ostreambuf_iterator "
              "input_iterator_tag output_iterator_tag forward_iterator_tag "
              "bidirectional_iterator_tag random_access_iterator_tag"},
    {.header = "latch", .names = "latch"},
    {.header = "limits", .names = "numeric_limits"},
    {.header = "list", .names = "list"},
    {.header = "locale",
     .names = "locale ctype use_facet has_facet numpunct codecvt num_put "
              "num_get time_put time_get money_put money_get moneypunct "
              "messages messages_base time_base money_base numpunct_byname"},
    {.header = "map", .names = "map multimap"},
    {.header = "memory",
     .names =
         "unique_ptr make_unique shared_ptr make_shared weak_ptr "
         "enable_shared_from_this allocator allocator_traits addressof "
         "default_delete pointer_traits static_pointer_cast "
         "dynamic_pointer_cast "
         "const_pointer_cast uninitialized_copy uninitialized_fill destroy_at "
         "align"},
    {.header = "memory_resource", .names = "pmr"},
    {.header = "mutex",
     .names =
         "mutex recursive_mutex timed_mutex lock_guard unique_lock scoped_lock "
         "once_flag call_once defer_lock try_to_lock adopt_lock try_lock"},
    {.header = "new",
     .names = "bad_alloc nothrow launder align_val_t set_new_handler"},
    {.header = "numbers", .names = "numbers"},
    {.header = "numeric",
     .names = "accumulate reduce inner_product transform_reduce partial_sum "
              "adjacent_difference iota gcd lcm midpoint inclusive_scan "
              "exclusive_scan"},
    {.header = "optional",
     .names = "optional nullopt nullopt_t make_optional "
              "bad_optional_access"},
    {.header = "ostream",
     .names = "ostream endl ends flush basic_ostream wostream"},
    {.header = "pthread.h", .names = "pthread_t pthread_self"},
    {.header = "queue", .names = "queue priority_queue"},
    {.header = "random",
     .names =
         "mt19937 mt19937_64 mersenne_twister_engine minstd_rand minstd_rand0 "
         "default_random_engine random_device seed_seq generate_canonical "
         "uniform_int_distribution uniform_real_distribution "
         "normal_distribution bernoulli_distribution discrete_distribution "
         "poisson_distribution exponential_distribution "
         "geometric_distribution"},
    {.header = "ratio", .names = "ratio milli micro nano"},
    {.header = "regex",
     .names = "regex wregex basic_regex regex_match regex_search regex_replace "
              "smatch cmatch match_results sub_match ssub_match csub_match "
              "sregex_iterator cregex_iterator regex_iterator "
              "sregex_token_iterator regex_token_iterator regex_error "
              "regex_constants"},
    {.header = "scoped_allocator", .names = "scoped_allocator_adaptor"},
    {.header = "semaphore", .names = "counting_semaphore binary_semaphore"},
    {.header = "set", .names = "set multiset"},
    {.header = "shared_mutex",
     .names = "shared_mutex shared_timed_mutex shared_lock"},
    {.header = "source_location", .names = "source_location"},
    {.header = "span",
     .names = "span as_bytes as_writable_bytes dynamic_extent"},
    {.header = "sstream",
     .names = "stringstream istringstream ostringstream stringbuf "
              "basic_stringstream "
              "basic_istringstream basic_ostringstream wstringstream "
              "wostringstream"},
    {.header = "stack", .names = "stack"},
    {.header = "stdexcept",
     .names =
         "logic_error domain_error invalid_argument length_error out_of_range "
         "runtime_error range_error overflow_error underflow_error"},
    {.header = "stop_token",
     .names = "stop_token stop_source stop_callback nostopstate"},
    {.header = "streambuf", .names = "streambuf basic_streambuf"},
    {.header = "string",
     .names =
         "string wstring u16string u32string basic_string to_string to_wstring "
         "stoi stol stoul stoll stoull stof stod stold getline hash"},
    {.header = "string_view",
     .names = "string_view wstring_view basic_string_view char_traits"},
    {.header = "syncstream",
     .names = "osyncstream wosyncstream basic_osyncstream syncbuf wsyncbuf "
              "basic_syncbuf"},
    {.header = "system_error",
     .names = "error_code error_condition error_category system_error errc "
              "generic_category system_category make_error_code"},
    {.header = "thread", .names = "thread jthread this_thread"},
    {.header = "tuple",
     .names = "tuple make_tuple tie forward_as_tuple tuple_cat apply "
              "make_from_tuple ignore"},
    {.header = "type_traits",
     .names =
         "enable_if enable_if_t is_same is_same_v decay decay_t conditional "
         "conditional_t remove_reference_t remove_cv_t is_integral_v "
         "is_floating_point_v is_base_of_v is_convertible_v true_type "
         "false_type "
         "integral_constant bool_constant void_t underlying_type_t "
         "is_trivially_copyable_v is_enum_v invoke_result_t is_arithmetic_v"},
    {.header = "typeindex", .names = "type_index"},
    {.header = "typeinfo", .names = "type_info bad_cast bad_typeid"},
    {.header = "unordered_map", .names = "unordered_map unordered_multimap"},
    {.header = "unordered_set", .names = "unordered_set unordered_multiset"},
    {.header = "utility",
     .names =
         "pair make_pair move forward swap exchange declval as_const in_place "
         "in_place_t piecewise_construct integer_sequence index_sequence "
         "make_index_sequence move_if_noexcept tuple_size tuple_element get"},
    {.header = "valarray",
     .names = "valarray slice gslice slice_array gslice_array mask_array "
              "indirect_array"},
    {.header = "variant",
     .names =
         "variant visit monostate holds_alternative get_if bad_variant_access "
         "variant_npos"},
    {.header = "vector", .names = "vector"},
});

/* C's headers, whose names frontend::library_header_of knows, with C++'s */
struct CHeader {
    std::string_view c, cxx;
};
static constexpr auto c_headers = std::to_array<CHeader>({
    {.c = "assert.h", .cxx = "cassert"},
    {.c = "ctype.h", .cxx = "cctype"},
    {.c = "errno.h", .cxx = "cerrno"},
    {.c = "float.h", .cxx = "cfloat"},
    {.c = "inttypes.h", .cxx = "cinttypes"},
    {.c = "limits.h", .cxx = "climits"},
    {.c = "locale.h", .cxx = "clocale"},
    {.c = "math.h", .cxx = "cmath"},
    {.c = "setjmp.h", .cxx = "csetjmp"},
    {.c = "signal.h", .cxx = "csignal"},
    {.c = "stdarg.h", .cxx = "cstdarg"},
    {.c = "stddef.h", .cxx = "cstddef"},
    {.c = "stdint.h", .cxx = "cstdint"},
    {.c = "stdio.h", .cxx = "cstdio"},
    {.c = "stdlib.h", .cxx = "cstdlib"},
    {.c = "string.h", .cxx = "cstring"},
    {.c = "time.h", .cxx = "ctime"},
    {.c = "wchar.h", .cxx = "cwchar"},
    {.c = "wctype.h", .cxx = "cwctype"},
});

/* (substr's own check throws, which nothing here can) */
static std::string_view part(std::string_view text, size_t from, size_t n)
{
    return {text.data() + from, std::min(n, text.size() - from)};
}

static bool has_word(std::string_view words, std::string_view word)
{
    while (!words.empty()) {
        const size_t end = words.find(' ');
        if (part(words, 0, end) == word)
            return true;
        if (end == std::string_view::npos)
            break;
        words.remove_prefix(end + 1);
    }
    return false;
}

std::string_view standard_header_of(std::string_view name)
{
    for (const HeaderNames &h : headers)
        if (has_word(h.names, name))
            return h.header;
    const std::string_view c = frontend::library_header_of(name);
    for (const CHeader &h : c_headers)
        if (h.c == c)
            return h.cxx;
    return {};
}

static bool is_name(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

std::string_view word_at(std::string_view text, size_t start)
{
    size_t end = start;
    while (end < text.size() && is_name(text[end]))
        end++;
    return end == start ? std::string_view() : part(text, start, end - start);
}

bool is_file_of(std::string_view file, std::string_view header)
{
    return file.ends_with(header) && file.size() > header.size() &&
           file[file.size() - header.size() - 1] == '/';
}

bool is_read_by_parts(std::string_view text,
                      common::VspanRange<const char *const> files)
{
    static constexpr std::string_view include = "#include <";
    size_t i = 0;
    while (i < text.size()) {
        const size_t end = std::min(text.find('\n', i), text.size());
        const std::string_view line = part(text, i, end - i);
        i = end + 1;
        if (line.empty() || line.starts_with("//") ||
            line.starts_with("#pragma"))
            continue;
        const size_t close = line.find('>');
        if (!line.starts_with(include) || close == line.npos)
            return false;
        const std::string_view header =
            part(line, include.size(), close - include.size());
        bool was_read = false;
        for (const std::string_view file : files)
            was_read |= is_file_of(file, header);
        if (!was_read)
            return false;
    }
    return true;
}

/* behind the comment or the string literal at `i`, or `i` itself */
static size_t behind(std::string_view text, size_t i)
{
    if (part(text, i, 2) == "//")
        return std::min(text.find('\n', i), text.size());
    if (part(text, i, 2) == "/*") {
        const size_t end = text.find("*/", i + 2);
        return end == std::string_view::npos ? text.size() : end + 2;
    }
    if (text[i] != '"')
        return i;
    for (i++; i < text.size() && text[i] != '"' && text[i] != '\n'; i++)
        if (text[i] == '\\')
            i++;
    return std::min(i + 1, text.size());
}

void forgotten_headers_find(std::string_view text,
                            common::vector<ForgottenHeader> &found)
{
    size_t i = 0;
    while (i < text.size()) {
        if (const size_t next = behind(text, i); next != i) {
            i = next;
            continue;
        }
        if (!is_name(text[i])) {
            i++;
            continue;
        }
        const std::string_view word = word_at(text, i);
        i += word.size();
        if (word != "std")
            continue;
        while (i < text.size() && (text[i] == ' ' || text[i] == '\n'))
            i++;
        if (part(text, i, 2) != "::")
            continue;
        i += 2;
        const size_t at = i;
        const std::string_view name = word_at(text, at);
        i += name.size();
        bool known = false;
        for (const ForgottenHeader &f : found)
            known |= f.name == name;
        if (known)
            continue;
        /* (every header of ours has these) */
        if (name == "size_t" || name == "ptrdiff_t" || name == "nullptr_t")
            continue;
        const std::string_view header = standard_header_of(name);
        for (const ForgottenHeader &f : found)
            known |= f.header == header;
        if (!header.empty() && !known)
            found.push_back({.header = header, .name = name, .offset = at});
    }
}

} // namespace vroom
