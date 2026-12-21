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
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

enum class Policy { Fifo, Lru, Nru };

Policy parse_policy(std::string_view name) {
    if (name == "FIFO") {
        return Policy::Fifo;
    }
    if (name == "LRU") {
        return Policy::Lru;
    }
    if (name == "NRU") {
        return Policy::Nru;
    }
    throw std::runtime_error("unknown policy '" + std::string(name) + "' (use FIFO, LRU, or NRU)");
}

std::string_view policy_name(Policy policy) {
    switch (policy) {
    case Policy::Fifo: return "FIFO";
    case Policy::Lru: return "LRU";
    case Policy::Nru: return "NRU";
    }
    throw std::logic_error("invalid cache policy");
}

struct Options {
    std::string config_file;
    std::string trace_file = "-";
    Policy policy = Policy::Fifo;
    bool help = false;
    bool verbose = false;
};


class CacheSet {
public:
    CacheSet(std::size_t associativity, Policy policy)
        : blocks(associativity), policy(policy) {}

    bool access(std::uint32_t tag);

    static std::size_t max_ways() {
        return std::vector<Block>{}.max_size();
    }

private:
    struct Block {
        std::uint32_t tag = 0;
        bool valid = false;

        std::size_t lru_age = 0;  // LRU rank: zero is the most recently used.
        bool nru_referenced = false;  // NRU reference bit.
    };

    Block& choose_victim();
    void access_block(Block& block);

    std::vector<Block> blocks;
    const Policy policy;
    std::size_t fifo_oldest = 0;
};


class Cache {
public:
    Cache(const std::string& config_file, Policy selected_policy)
        : policy(selected_policy) {
        if (!config_file.empty()) {
            read_config(config_file);
        }
        if (set_count > sets.max_size()) {
            throw std::length_error("Cache_sets exceeds the supported number of sets");
        }
        sets.resize(static_cast<std::size_t>(set_count));
    }

    void simulate(std::istream& input, const std::string& source, bool verbose);
    void print_summary() const;

private:
    void read_config(const std::string& path);
    CacheSet& get_set(std::uint64_t set_index);
    void access(std::uint32_t address, char op, std::string_view address_text, bool verbose);
    std::uint64_t address_space() const {
        return std::uint64_t{1} << address_bits;
    }

    int address_bits = 32;
    std::uint64_t block_size = 4;
    std::uint64_t set_count = 4;
    std::uint64_t associativity = 2;
    const Policy policy;

    std::vector<std::unique_ptr<CacheSet>> sets;
    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
};


bool CacheSet::access(std::uint32_t tag) {
    /**
     * Access the cache. True: cache hit, False: cache miss. 
     */

    // Search valid block with the same tag. If found, then it's a cache hit.
    const auto match = std::find_if(blocks.begin(), blocks.end(), [tag](const Block& block) {
        return block.valid && block.tag == tag;
    });
    if (match != blocks.end()) {
        // Cache hit
        access_block(*match);
        return true;
    }

    // Cache miss: Search for empty (invalid) block. If none found, evict an existing valid block.
    const auto empty = std::find_if(blocks.begin(), blocks.end(), [](const Block& block) {
        return !block.valid;
    });
    auto& block = empty == blocks.end() ? choose_victim() : *empty;
    block.tag = tag;
    access_block(block);
    return false;
}


CacheSet::Block& CacheSet::choose_victim() {
    /**
     * Choose the victim of the block eviction. Returns the reference of the victim block.
     */
    switch (policy) {
    case Policy::Fifo: {
        auto& victim = blocks[fifo_oldest];
        fifo_oldest = (fifo_oldest + 1) % blocks.size();
        return victim;
    }
    
    case Policy::Lru:
        return *std::max_element(blocks.begin(), blocks.end(), [](const Block& lhs, const Block& rhs) {
            return lhs.lru_age < rhs.lru_age;
        });

    case Policy::Nru:
        for (auto& block : blocks) {
            if (!block.nru_referenced) {
                return block;
            }
        }
        // If all reference bits are set, clear all bits and pick the first block.
        for (auto& block : blocks) {
            block.nru_referenced = false;
        }
        return blocks.front();
    }
    throw std::logic_error("invalid cache policy");
}


void CacheSet::access_block(Block& block) {
    if (policy == Policy::Lru) {
        // LRU: Increment all block ages by 1, set the accessed block age to 0.
        for (auto& other : blocks) {
            if (other.valid && (!block.valid || other.lru_age < block.lru_age)) {
                ++other.lru_age;
            }
        }
        block.lru_age = 0;

    } else if (policy == Policy::Nru) {
        // NRU: Set referenced bit to 1.
        block.nru_referenced = true;
    }
    block.valid = true;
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
            options.policy = parse_policy(optarg);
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
    if (associativity > CacheSet::max_ways()) {
        throw std::runtime_error(path + ": Associativity exceeds the supported number of ways per set");
    }
}

CacheSet& Cache::get_set(std::uint64_t set_index) {
    auto& set = sets[static_cast<std::size_t>(set_index)];
    if (!set) {
        set = std::make_unique<CacheSet>(static_cast<std::size_t>(associativity), policy);
    }
    return *set;
}

void Cache::access(std::uint32_t address, char op, std::string_view address_text, bool verbose) {
    // With power-of-two sizes, division removes low bits and modulo selects them.
    const auto block = address / block_size;
    const auto set_index = block % set_count;
    const auto tag = static_cast<std::uint32_t>(block / set_count);
    auto& cache_set = get_set(set_index);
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

        access(address, op, address_text, verbose);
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
              << "Policy         : " << policy_name(policy) << "\n\n"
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

void run_simulation(const Options& options) {
    Cache cache(options.config_file, options.policy);
    if (options.trace_file == "-") {
        cache.simulate(std::cin, "standard input", options.verbose);
    } else {
        std::ifstream trace(options.trace_file);
        if (!trace) {
            throw std::runtime_error("cannot open trace file '" + options.trace_file + "'");
        }
        cache.simulate(trace, options.trace_file, options.verbose);
    }
    cache.print_summary();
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
        run_simulation(options);
        return EXIT_SUCCESS;

    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
