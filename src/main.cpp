#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <system_error>
#include <cctype>
#include <ctime>

#ifdef _WIN32
#    include <windows.h>
#endif

namespace fs = std::filesystem;

namespace ansi {

static bool g_enabled = true;

void enable_virtual_terminal() {
#ifdef _WIN32
    HANDLE stdout_handle = GetStdHandle(STD_OUTPUT_HANDLE);
    if (stdout_handle == INVALID_HANDLE_VALUE) {
        g_enabled = false;
        return;
    }
    if (!SetConsoleOutputCP(CP_UTF8) || !SetConsoleCP(CP_UTF8)) {
        g_enabled = false;
        return;
    }
    DWORD mode = 0;
    if (!GetConsoleMode(stdout_handle, &mode)) {
        g_enabled = false;
        return;
    }
    if (!(mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
        if (!SetConsoleMode(stdout_handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
            g_enabled = false;
            return;
        }
    }
#endif
    g_enabled = true;
}

std::string wrap(const std::string& text, const char* code) {
    if (!g_enabled) {
        return text;
    }
    std::string result;
    result.reserve(text.size() + 10);
    result.append("\033[");
    result.append(code);
    result.append("m");
    result.append(text);
    result.append("\033[0m");
    return result;
}

std::string headline(const std::string& text) { return wrap(text, "36;1"); }
std::string success(const std::string& text) { return wrap(text, "32;1"); }
std::string warning(const std::string& text) { return wrap(text, "33;1"); }
std::string error(const std::string& text) { return wrap(text, "31;1"); }
std::string emphasize(const std::string& text) { return wrap(text, "35;1"); }
std::string file(const std::string& text) { return wrap(text, "37"); }
std::string directory(const std::string& text) { return wrap(text, "34;1"); }
std::string symlink(const std::string& text) { return wrap(text, "36"); }

} // namespace ansi

std::string human_size(uintmax_t bytes) {
    static const char* suffixes[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB"};
    double value = static_cast<double>(bytes);
    size_t index = 0;
    while (value >= 1024.0 && index + 1 < std::size(suffixes)) {
        value /= 1024.0;
        ++index;
    }
    std::ostringstream oss;
    if (index == 0) {
        oss << static_cast<uintmax_t>(value) << ' ' << suffixes[index];
    } else {
        oss << std::fixed << std::setprecision(value < 10.0 ? 2 : 1) << value << ' ' << suffixes[index];
    }
    return oss.str();
}

std::string path_to_utf8(const fs::path& path) {
#ifdef _WIN32
    return path.u8string();
#else
    return path.string();
#endif
}

fs::path path_from_utf8(const std::string& text) {
#ifdef _WIN32
    return fs::u8path(text);
#else
    return fs::path(text);
#endif
}

#ifdef _WIN32
std::string wide_to_utf8(const std::wstring& value) {
    if (value.empty()) {
        return {};
    }
    int size_required = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (size_required <= 0) {
        return {};
    }
    std::string result(static_cast<size_t>(size_required), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), result.data(), size_required, nullptr, nullptr);
    return result;
}
#endif

std::tm to_local_tm(std::time_t tt) {
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    return tm;
}

std::string format_timestamp(const fs::file_time_type& time_point) {
    using namespace std::chrono;
    const auto sctp = time_point_cast<system_clock::duration>(time_point - fs::file_time_type::clock::now() + system_clock::now());
    const std::time_t tt = system_clock::to_time_t(sctp);
    std::tm tm = to_local_tm(tt);
    std::ostringstream oss;
    oss << std::put_time(&tm, "%Y-%m-%d %H:%M");
    return oss.str();
}

bool is_hidden(const fs::path& path) {
    const auto filename = path.filename();
    if (filename.empty()) {
        return false;
    }
#ifdef _WIN32
    DWORD attrs = GetFileAttributesW(path.wstring().c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        return false;
    }
    return (attrs & FILE_ATTRIBUTE_HIDDEN) != 0;
#else
    const auto name = filename.string();
    return !name.empty() && name.front() == '.';
#endif
}

void print_usage() {
    std::cout << "winkits - smart colorful CLI toolkit\n\n"
              << "Usage:\n"
              << "  winkits <command> [options]\n\n"
              << "Commands:\n"
              << "  tree [path] [--depth N] [--all]   Show directory tree\n"
              << "  df [-h] [path]                     Show filesystem usage\n"
              << "  du [path] [--max-depth N]          Estimate disk usage\n"
              << "  ls [path] [--all] [--bytes]        List entries with size\n";
}

void render_tree(const fs::path& root, int max_depth, bool include_hidden);
void command_df(const fs::path& target, bool human_readable);
void command_du(const fs::path& target, int max_depth);
void command_ls(const fs::path& target, bool include_hidden, bool bytes);

void render_tree_node(const fs::path& path,
                      int current_depth,
                      int max_depth,
                      std::vector<bool>& connectors,
                      bool include_hidden) {
    std::error_code ec;
    const bool is_dir = fs::is_directory(path, ec);
    const bool is_sym = fs::is_symlink(path, ec);
    const bool is_file = fs::is_regular_file(path, ec);

    std::string name = path.filename().u8string();
    if (name.empty()) {
        name = path.u8string();
    }
    if (is_dir) {
        name = ansi::directory(name);
    } else if (is_sym) {
        name = ansi::symlink(name);
    } else if (is_file) {
        name = ansi::file(name);
    }

    if (!connectors.empty()) {
        std::string prefix;
        for (size_t i = 0; i + 1 < connectors.size(); ++i) {
            prefix += connectors[i] ? "    " : "│   ";
        }
        prefix += connectors.back() ? "└── " : "├── ";
        std::cout << prefix << name << '\n';
    } else {
        std::cout << name << '\n';
    }

    if (!is_dir) {
        return;
    }
    if (max_depth >= 0 && current_depth >= max_depth) {
        return;
    }

    std::vector<fs::directory_entry> children;
    for (fs::directory_iterator it{path, ec}; !ec && it != fs::directory_iterator{}; ++it) {
        if (!include_hidden && is_hidden(it->path())) {
            continue;
        }
        children.push_back(*it);
    }
    if (ec) {
        std::cerr << ansi::warning("[warn] unable to read directory: ") << path_to_utf8(path) << '\n';
        return;
    }

    std::sort(children.begin(), children.end(), [](const fs::directory_entry& a, const fs::directory_entry& b) {
        return a.path().filename().u8string() < b.path().filename().u8string();
    });

    for (size_t i = 0; i < children.size(); ++i) {
        connectors.push_back(i + 1 == children.size());
        render_tree_node(children[i].path(), current_depth + 1, max_depth, connectors, include_hidden);
        connectors.pop_back();
    }
}

void render_tree(const fs::path& root, int max_depth, bool include_hidden) {
    if (!fs::exists(root)) {
        std::cerr << ansi::error("[error] path not found: ") << path_to_utf8(root) << '\n';
        return;
    }
    std::cout << ansi::headline(path_to_utf8(root.lexically_normal())) << '\n';
    std::vector<bool> connectors;
    render_tree_node(root, 0, max_depth, connectors, include_hidden);
}

void command_df(const fs::path& target, bool human_readable) {
    std::error_code ec;
    fs::space_info info = fs::space(target, ec);
    if (ec) {
        std::cerr << ansi::error("[error] unable to query space for: ") << path_to_utf8(target) << '\n';
        return;
    }

    const uintmax_t total = info.capacity;
    const uintmax_t available = info.available;
    const uintmax_t free = info.free;
    const uintmax_t used = total >= free ? total - free : 0;

    auto format_size = [&](uintmax_t value) {
        if (human_readable) {
            return human_size(value);
        }
        std::ostringstream oss;
        oss << value;
        return oss.str();
    };

    std::cout << ansi::headline("Filesystem usage") << " - " << path_to_utf8(target.lexically_normal()) << '\n';
    std::cout << std::left << std::setw(16) << "Total"
              << std::setw(16) << "Used"
              << std::setw(16) << "Free"
              << std::setw(16) << "Avail" << '\n';
    std::cout << std::left << std::setw(16) << format_size(total)
              << std::setw(16) << format_size(used)
              << std::setw(16) << format_size(free)
              << std::setw(16) << format_size(available)
              << '\n';
}

uintmax_t accumulate_size(const fs::path& path, int max_depth, int current_depth) {
    std::error_code ec;
    if (!fs::exists(path, ec)) {
        return 0;
    }
    if (fs::is_symlink(path, ec)) {
        return 0;
    }
    if (fs::is_regular_file(path, ec)) {
        return fs::file_size(path, ec);
    }
    if (!fs::is_directory(path, ec)) {
        return 0;
    }
    uintmax_t total = 0;
    for (fs::directory_iterator it{path, ec}; !ec && it != fs::directory_iterator{}; ++it) {
        if (it->is_symlink()) {
            continue;
        }
        if (it->is_directory()) {
            if (max_depth >= 0 && current_depth >= max_depth) {
                continue;
            }
            total += accumulate_size(it->path(), max_depth, current_depth + 1);
        } else if (it->is_regular_file()) {
            total += it->file_size();
        }
    }
    return total;
}

void command_du(const fs::path& target, int max_depth) {
    std::error_code ec;
    if (!fs::exists(target, ec)) {
        std::cerr << ansi::error("[error] path not found: ") << path_to_utf8(target) << '\n';
        return;
    }
    if (fs::is_regular_file(target, ec)) {
        const auto size = fs::file_size(target, ec);
        std::cout << human_size(size) << '\t' << path_to_utf8(target.lexically_normal()) << '\n';
        return;
    }
    uintmax_t total = accumulate_size(target, max_depth, 0);
    std::cout << ansi::headline("Disk usage") << " - " << path_to_utf8(target.lexically_normal()) << '\n';
    std::cout << human_size(total) << '\t' << path_to_utf8(target) << '\n';

    if (fs::is_directory(target, ec)) {
        std::vector<std::pair<uintmax_t, fs::path>> children;
        for (fs::directory_iterator it{target, ec}; !ec && it != fs::directory_iterator{}; ++it) {
            if (it->is_symlink()) {
                continue;
            }
            const int remaining_depth = max_depth >= 0 ? max_depth - 1 : max_depth;
            uintmax_t child_size = accumulate_size(it->path(), remaining_depth, 1);
            children.emplace_back(child_size, it->path());
        }
        std::sort(children.begin(), children.end(), [](const auto& a, const auto& b) {
            return a.first > b.first;
        });
        for (const auto& [size, path] : children) {
            std::cout << std::setw(12) << human_size(size) << "  " << path.filename().u8string() << '\n';
        }
    }
}

struct ListEntry {
    std::string name;
    fs::path path;
    std::string time;
    uintmax_t size = 0;
    bool is_dir = false;
    bool is_symlink = false;
    bool is_regular = false;
};

void command_ls(const fs::path& target, bool include_hidden, bool bytes) {
    std::error_code ec;
    fs::path root = target.empty() ? fs::current_path() : target;
    if (!fs::exists(root, ec)) {
        std::cerr << ansi::error("[error] path not found: ") << path_to_utf8(target) << '\n';
        return;
    }
    if (fs::is_regular_file(root, ec)) {
        ListEntry entry;
        entry.path = root;
        entry.name = root.filename().u8string();
        entry.is_regular = true;
        entry.size = fs::file_size(root, ec);
        entry.time = format_timestamp(fs::last_write_time(root, ec));
        const std::string size_str = bytes ? std::to_string(entry.size) : human_size(entry.size);
        std::cout << std::left << std::setw(8) << "FILE"
                  << std::setw(16) << size_str
                  << std::setw(18) << entry.time
                  << ansi::file(entry.name) << '\n';
        return;
    }

    std::vector<ListEntry> entries;
    for (fs::directory_iterator it{root, ec}; !ec && it != fs::directory_iterator{}; ++it) {
        if (!include_hidden && is_hidden(it->path())) {
            continue;
        }
        ListEntry entry;
        entry.path = it->path();
        entry.name = it->path().filename().u8string();
        entry.is_dir = it->is_directory();
        entry.is_symlink = it->is_symlink();
        entry.is_regular = it->is_regular_file();
        entry.time = format_timestamp(fs::last_write_time(it->path(), ec));
        if (entry.is_regular) {
            entry.size = fs::file_size(it->path(), ec);
        } else {
            entry.size = 0;
        }
        entries.push_back(std::move(entry));
    }
    if (ec) {
        std::cerr << ansi::warning("[warn] unable to list directory: ") << path_to_utf8(root) << '\n';
    }

    std::sort(entries.begin(), entries.end(), [](const ListEntry& a, const ListEntry& b) {
        if (a.is_dir != b.is_dir) {
            return a.is_dir > b.is_dir;
        }
        return a.name < b.name;
    });

    std::cout << ansi::headline("Listing") << " - " << path_to_utf8(root.lexically_normal()) << '\n';
    std::cout << std::left << std::setw(8) << "TYPE"
              << std::setw(16) << (bytes ? "BYTES" : "SIZE")
              << std::setw(18) << "MODIFIED"
              << "NAME" << '\n';

    for (const auto& entry : entries) {
        std::string type;
        std::string name = entry.name;
        if (entry.is_dir) {
            type = "DIR";
            name = ansi::directory(name);
        } else if (entry.is_symlink) {
            type = "LNK";
            name = ansi::symlink(name);
        } else if (entry.is_regular) {
            type = "FILE";
            name = ansi::file(name);
        } else {
            type = "OTHER";
        }
        const std::string size_str = entry.is_dir ? "-" : (bytes ? std::to_string(entry.size) : human_size(entry.size));
        std::cout << std::left << std::setw(8) << type
                  << std::setw(16) << size_str
                  << std::setw(18) << entry.time
                  << name << '\n';
    }
}

int cli_main(const std::vector<std::string>& argv_utf8) {
    ansi::enable_virtual_terminal();

    if (argv_utf8.size() <= 1) {
        print_usage();
        return 0;
    }

    std::string command = argv_utf8[1];
    std::vector<std::string> args;
    args.reserve(argv_utf8.size() - 2);
    for (size_t i = 2; i < argv_utf8.size(); ++i) {
        args.push_back(argv_utf8[i]);
    }
    std::transform(command.begin(), command.end(), command.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });

    try {
        if (command == "tree") {
            fs::path target = fs::current_path();
            int depth = -1;
            bool include_hidden = false;
            bool target_set = false;
            for (size_t i = 0; i < args.size(); ++i) {
                if ((args[i] == "--depth" || args[i] == "-d") && i + 1 < args.size()) {
                    depth = std::stoi(args[++i]);
                } else if (args[i] == "--all" || args[i] == "-a") {
                    include_hidden = true;
                } else if (!args[i].empty() && args[i].front() == '-' && args[i] != "-") {
                    throw std::invalid_argument("Unknown option for tree: " + args[i]);
                } else {
                    target = path_from_utf8(args[i]);
                    target_set = true;
                }
            }
            if (!target_set && !args.empty() && !args[0].empty() && args[0].front() != '-') {
                target = path_from_utf8(args[0]);
            }
            render_tree(target, depth, include_hidden);
        } else if (command == "df") {
            fs::path target = fs::current_path();
            bool human_readable = false;
            for (const auto& arg : args) {
                if (arg == "-h" || arg == "--human") {
                    human_readable = true;
                } else if (!arg.empty() && arg.front() == '-' && arg != "-") {
                    throw std::invalid_argument("Unknown option for df: " + arg);
                } else {
                    target = path_from_utf8(arg);
                }
            }
            command_df(target, human_readable);
        } else if (command == "du") {
            fs::path target = fs::current_path();
            int max_depth = -1;
            for (size_t i = 0; i < args.size(); ++i) {
                if ((args[i] == "--max-depth" || args[i] == "-d") && i + 1 < args.size()) {
                    max_depth = std::stoi(args[++i]);
                } else if (!args[i].empty() && args[i].front() == '-' && args[i] != "-") {
                    throw std::invalid_argument("Unknown option for du: " + args[i]);
                } else {
                    target = path_from_utf8(args[i]);
                }
            }
            command_du(target, max_depth);
        } else if (command == "ls") {
            fs::path target = fs::current_path();
            bool include_hidden = false;
            bool bytes = false;
            for (const auto& arg : args) {
                if (arg == "--all" || arg == "-a") {
                    include_hidden = true;
                } else if (arg == "--bytes") {
                    bytes = true;
                } else if (!arg.empty() && arg.front() == '-' && arg != "-") {
                    throw std::invalid_argument("Unknown option for ls: " + arg);
                } else {
                    target = path_from_utf8(arg);
                }
            }
            command_ls(target, include_hidden, bytes);
        } else {
            std::cerr << ansi::error("[error] unknown command: ") << command << '\n';
            print_usage();
            return 1;
        }
    } catch (const std::exception& ex) {
        std::cerr << ansi::error("[error] ") << ex.what() << '\n';
        return 1;
    }

    return 0;
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> utf8_args;
    utf8_args.reserve(static_cast<size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        utf8_args.push_back(wide_to_utf8(argv[i]));
    }
    return cli_main(utf8_args);
}
#else
int main(int argc, char** argv) {
    std::vector<std::string> utf8_args;
    utf8_args.reserve(static_cast<size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        utf8_args.emplace_back(argv[i]);
    }
    return cli_main(utf8_args);
}
#endif
