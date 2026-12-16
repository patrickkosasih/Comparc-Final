#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <getopt.h>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {

struct Options {
    std::string config_file;
    std::string trace_file = "-";
    std::string policy = "FIFO";
    bool help = false;
    bool verbose = false;
};

class FifoSet {
public:
    explicit FifoSet(std::uint64_t associativity) : capacity(associativity) {}

    bool access(std::uint64_t tag);

private:
    const std::uint64_t capacity;
    std::vector<std::uint64_t> tags;
    std::size_t oldest_way = 0;
};

class Cache {
public:
    explicit Cache(const std::string& config_file) {
        if (!config_file.empty()) {
            read_config(config_file);
        }
    }

    void simulate(std::istream& input, const std::string& source, bool verbose);
    void print_summary() const;

private:
    void read_config(const std::string& path);
    std::uint64_t address_space() const {
        return std::uint64_t{1} << address_bits;
    }

    int address_bits = 32;
    std::uint64_t block_size = 4;
    std::uint64_t set_count = 4;
    std::uint64_t associativity = 2;

    std::unordered_map<std::uint64_t, FifoSet> sets;
    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
};


bool FifoSet::access(std::uint64_t tag) {
    if (std::find(tags.begin(), tags.end(), tag) != tags.end()) {
        return true;
    }

    if (tags.size() < capacity) {
        tags.push_back(tag);
    } else {
        // Once the set fills, cycle through ways in insertion order.
        tags[oldest_way] = tag;
        oldest_way = (oldest_way + 1) % tags.size();
    }
    return false;
}

constexpr std::string_view whitespace = " \t\r\n\f\v";

std::string_view trim(std::string_view value) {
    const auto start = value.find_first_not_of(whitespace);
    if (start == std::string_view::npos) {
        return {};
    }
    return value.substr(start, value.find_last_not_of(whitespace) - start + 1);
}

bool parse_options(int argc, char* argv[], Options& options) {
    constexpr option long_options[] = {
        {"config", required_argument, nullptr, 'c'},
        {"policy", required_argument, nullptr, 'p'},
        {"help", no_argument, nullptr, 'h'},
        {"verbose", no_argument, nullptr, 'v'},
        {nullptr, 0, nullptr, 0},
    };

    int flag;
    while ((flag = getopt_long(argc, argv, "c:p:", long_options, nullptr)) != -1) {
        switch (flag) {
        case 'c':
            options.config_file = optarg;
            if (options.config_file.empty()) {
                throw std::runtime_error("configuration file name must not be empty");
            }
            break;
        case 'p':
            options.policy = optarg;
            if (options.policy != "FIFO" && options.policy != "LRU" && options.policy != "NRU") {
                throw std::runtime_error("unknown policy '" + options.policy + "' (use FIFO, LRU, or NRU)");
            }
            break;
        case 'h':
            options.help = true;
            break;
        case 'v':
            options.verbose = true;
            break;
        default:
            return false;  // getopt_long reports invalid options and missing arguments.
        }
    }

    if (argc - optind > 1) {
        throw std::runtime_error("expected at most one trace file");
    }
    if (optind < argc) {
        options.trace_file = argv[optind];
        if (options.trace_file.empty()) {
            throw std::runtime_error("trace file name must not be empty");
        }
    }
    return true;
}

void print_help(const char* program) {
    std::cout << "Usage: " << program << " [OPTIONS] [FILE]\n"
              << "Simulate cache accesses from FILE or standard input (omit FILE or use -).\n\n"
              << "  -c, --config FILE    Read a cache configuration (default: 32-bit addresses,\n"
              << "                       4-byte blocks, 4 sets, 2 ways)\n"
              << "  -p, --policy POLICY  Select FIFO (default), LRU, or NRU\n"
              << "                       LRU and NRU are not yet implemented\n"
              << "      --verbose        Print each access before the summary\n"
              << "      --help           Show this help\n";
}

bool is_power_of_two(std::uint64_t value) {
    return value != 0 && (value & (value - 1)) == 0;
}

void Cache::read_config(const std::string& path) {
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("cannot open configuration file '" + path + "'");
    }

    std::uint64_t parsed_address_bits = 0;
    struct Field {
        std::string_view name;
        std::uint64_t& value;
        bool seen = false;
    };
    std::array<Field, 4> fields{{
        {"Address_bits", parsed_address_bits},
        {"Block_size", block_size},
        {"Cache_sets", set_count},
        {"Associativity", associativity},
    }};

    std::string line;
    std::size_t line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        const auto entry = trim(line);
        if (entry.empty() || entry.front() == '#') {
            continue;
        }

        const auto location = path + ':' + std::to_string(line_number) + ": ";
        const auto colon = entry.find(':');
        if (colon == std::string_view::npos) {
            throw std::runtime_error(location + "expected a key: value pair");
        }
        const auto key = trim(entry.substr(0, colon));
        const auto field = std::find_if(fields.begin(), fields.end(), [key](const Field& item) {
            return item.name == key;
        });
        if (field == fields.end()) {
            throw std::runtime_error(location + "unknown field '" + std::string(key) + "'");
        }
        if (field->seen) {
            throw std::runtime_error(location + "duplicate field '" + std::string(key) + "'");
        }

        const auto value = trim(entry.substr(colon + 1));
        if (value.empty()) {
            throw std::runtime_error(location + "expected a decimal integer for " + std::string(key));
        }
        const auto end = value.data() + value.size();
        const auto result = std::from_chars(value.data(), end, field->value);
        if (result.ec != std::errc{} || result.ptr != end) {
            throw std::runtime_error(location + "expected a decimal integer for " + std::string(key));
        }
        field->seen = true;
    }
    if (input.bad() || !input.eof()) {
        throw std::runtime_error("cannot read configuration file '" + path + "'");
    }
    for (const auto& field : fields) {
        if (!field.seen) {
            throw std::runtime_error(path + ": missing field '" + std::string(field.name) + "'");
        }
    }

    if (parsed_address_bits == 0 || parsed_address_bits > 32) {
        throw std::runtime_error(path + ": Address_bits must be between 1 and 32");
    }
    address_bits = static_cast<int>(parsed_address_bits);
    if (!is_power_of_two(block_size) || !is_power_of_two(set_count)) {
        throw std::runtime_error(path + ": Block_size and Cache_sets must be positive powers of two");
    }
    if (block_size > address_space() / set_count) {
        throw std::runtime_error(path + ": block offset and set index exceed Address_bits");
    }
    const auto bytes_per_way = block_size * set_count;
    if (associativity == 0 || associativity > std::numeric_limits<std::uint64_t>::max() / bytes_per_way) {
        throw std::runtime_error(path + ": Associativity must be positive and cache size must fit in 64 bits");
    }
}

void Cache::simulate(std::istream& input, const std::string& source, bool verbose) {
    const auto address_limit = address_space();
    std::string line;
    std::size_t line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        const auto entry = trim(line);
        if (entry.empty() || entry.front() == '#') {
            continue;
        }

        const char op = entry.front();
        if ((op != 'L' && op != 'S' && op != 'M') || entry.find_first_of(whitespace) != 1) {
            throw std::runtime_error(source + ':' + std::to_string(line_number) + ": expected an L, S, or M operation followed by an address");
        }
        const auto address_text = trim(entry.substr(1));
        if (address_text.size() != 10 || address_text.substr(0, 2) != "0x") {
            throw std::runtime_error(source + ':' + std::to_string(line_number) + ": expected an address in 0x00000000 format");
        }
        std::uint32_t address = 0;
        const auto end = address_text.data() + address_text.size();
        const auto result = std::from_chars(address_text.data() + 2, end, address, 16);
        if (result.ec != std::errc{} || result.ptr != end) {
            throw std::runtime_error(source + ':' + std::to_string(line_number) + ": invalid hexadecimal address");
        }
        if (address >= address_limit) {
            throw std::runtime_error(source + ':' + std::to_string(line_number) + ": address exceeds configured Address_bits");
        }

        // With power-of-two sizes, division removes low bits and modulo selects them.
        const auto block = address / block_size;
        const auto set_index = block % set_count;
        const auto tag = block / set_count;
        auto& cache_set = sets.try_emplace(set_index, associativity).first->second;
        const int accesses = op == 'M' ? 2 : 1;
        for (int i = 0; i < accesses; ++i) {
            const bool hit = cache_set.access(tag);
            if (hit) {
                ++hits;
            } else {
                ++misses;
            }
            if (verbose) {
                std::cout << "Address: " << address_text << "  Set: " << set_index << "  Tag: 0x"
                          << std::hex << tag << std::dec << "  " << (hit ? "Hit" : "Miss") << '\n';
            }
        }
    }
    if (input.bad() || !input.eof()) {
        throw std::runtime_error("cannot read " + source);
    }
    if (verbose && (hits != 0 || misses != 0)) {
        std::cout << '\n';
    }
}

void Cache::print_summary() const {
    const auto total = hits + misses;
    const auto cache_size = block_size * set_count * associativity;
    const auto total_as_double = static_cast<double>(total);
    const double hit_rate = total == 0 ? 0.0 : 100.0 * static_cast<double>(hits) / total_as_double;
    const double miss_rate = total == 0 ? 0.0 : 100.0 * static_cast<double>(misses) / total_as_double;

    std::cout << "Configuration\n"
              << "-------------\n"
              << "Address bits   : " << address_bits << '\n'
              << "Block size     : " << block_size << " bytes\n"
              << "Sets           : " << set_count << '\n'
              << "Associativity  : " << associativity << '\n'
              << "Cache size     : " << cache_size << " B\n"
              << "Policy         : FIFO\n\n"
              << "Result Stats\n"
              << "------------\n"
              << "Total accesses : " << total << '\n'
              << "Hits           : " << hits << '\n'
              << "Misses         : " << misses << '\n'
              << std::fixed << std::setprecision(2)
              << "Hit rate       : " << hit_rate << "%\n"
              << "Miss rate      : " << miss_rate << "%\n"
              << "Cost           : " << misses << '\n';
}

}  // namespace

int main(int argc, char* argv[]) {
    try {
        Options options;
        if (!parse_options(argc, argv, options)) {
            return EXIT_FAILURE;
        }
        if (options.help) {
            print_help(argv[0]);
            return EXIT_SUCCESS;
        }
        if (options.policy != "FIFO") {
            std::cout << options.policy << " is not yet implemented\n";
            return EXIT_SUCCESS;
        }

        Cache cache(options.config_file);

        if (options.trace_file == "-") {
            // Read from standard input
            cache.simulate(std::cin, "standard input", options.verbose);
        } else {
            // Read trace file
            std::ifstream trace(options.trace_file);
            if (!trace) {
                throw std::runtime_error("cannot open trace file '" + options.trace_file + "'");
            }
            cache.simulate(trace, options.trace_file, options.verbose);
        }

        cache.print_summary();
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
