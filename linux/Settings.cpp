#include "Settings.h"
#include <charconv>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string_view>
#include <unistd.h>

namespace drink {
namespace {
namespace fs = std::filesystem;
constexpr std::string_view general = "[General]";
constexpr std::string_view interval = "IntervalMinutes";
constexpr std::string_view automatic = "AutomaticUpdates";

fs::path configHome() {
    const auto *xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg != nullptr && fs::path(xdg).is_absolute()) {
        return xdg;
    }
    const auto *home = std::getenv("HOME");
    if (home != nullptr && fs::path(home).is_absolute()) {
        return fs::path(home) / ".config";
    }
    return {};
}

std::string_view trimmed(std::string_view text) {
    constexpr std::string_view spaces = " \t\r";
    const auto start = text.find_first_not_of(spaces);
    if (start == std::string_view::npos) {
        return {};
    }
    return text.substr(start, text.find_last_not_of(spaces) - start + 1);
}

// Keep comments, unrelated sections and unknown preferences when editing.
struct Document {
    std::vector<std::string> lines;
    std::optional<std::size_t> section;
    std::optional<std::size_t> match;

    void load(std::istream &input, std::string_view key) {
        bool inGeneral = false;
        for (std::string line; std::getline(input, line);) {
            const auto text = trimmed(line);
            if (text.starts_with('[')) {
                inGeneral = text == general;
                if (inGeneral) {
                    section = lines.size();
                }
            } else if (inGeneral) {
                const auto equals = text.find('=');
                if (equals != std::string_view::npos &&
                    trimmed(text.substr(0, equals)) == key) {
                    match = lines.size();
                }
            }
            lines.push_back(std::move(line));
        }
    }

    std::string replace(const std::string &line) {
        if (match) {
            lines[*match] = line;
        } else if (section) {
            lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(*section) +
                             1,
                         line);
        } else {
            lines.emplace_back(general);
            lines.push_back(line);
        }
        std::string text;
        for (const auto &item : lines) {
            text += item;
            text += '\n';
        }
        return text;
    }
};

std::optional<std::string> readValue(const fs::path &path,
                                     std::string_view key) {
    std::ifstream input(path);
    Document doc;
    doc.load(input, key);
    if (!doc.match) {
        return std::nullopt;
    }
    const std::string_view line = doc.lines[*doc.match];
    return std::string(trimmed(line.substr(line.find('=') + 1)));
}

bool replaceFile(const fs::path &path, const std::string &text) {
    auto temporary = path.string() + ".XXXXXX";
    const int fd = ::mkstemp(temporary.data());
    if (fd < 0) {
        return false;
    }
    const auto count = ::write(fd, text.data(), text.size());
    const bool closed = ::close(fd) == 0;
    std::error_code error;
    if (closed && count >= 0 &&
        static_cast<std::size_t>(count) == text.size()) {
        fs::rename(temporary, path, error);
        if (!error) {
            return true;
        }
    }
    fs::remove(temporary, error);
    return false;
}

bool saveValue(const fs::path &path, std::string_view key,
               const std::string &value) {
    if (path.empty()) {
        return false;
    }
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    if (error) {
        return false;
    }
    Document doc;
    const auto status = fs::symlink_status(path, error);
    if (status.type() != fs::file_type::not_found) {
        // A declaratively managed symlink or read-only file must stay intact.
        if (!fs::is_regular_file(status) || ::access(path.c_str(), W_OK) != 0) {
            return false;
        }
        std::ifstream input(path);
        doc.load(input, key);
        if (!input.eof() || input.bad()) {
            return false;
        }
    }
    return replaceFile(path, doc.replace(std::string(key) + "=" + value));
}
} // namespace

Settings::Settings(bool development) {
    const auto base = configHome();
    if (!base.empty()) {
        file = base / "drink" / (development ? "drink-dev.conf" : "drink.conf");
        legacy = base / "Napolitain" /
                 (development ? "Drink Dev.conf" : "Drink.conf");
    }
}

std::uint32_t Settings::intervalMinutes() const {
    const auto text = readValue(file, interval).value_or("");
    std::uint32_t minutes = 0;
    const auto *end = std::to_address(text.end());
    const auto result = std::from_chars(text.data(), end, minutes);
    return result.ec == std::errc{} && result.ptr == end ? minutes : 0;
}

bool Settings::saveInterval(std::uint32_t minutes) const {
    return saveValue(file, interval, std::to_string(minutes));
}

bool Settings::automaticUpdates() const {
    const auto value = readValue(file, automatic);
    return !value || *value == "true" || *value == "1";
}

bool Settings::saveAutomaticUpdates(bool enabled) const {
    return saveValue(file, automatic, enabled ? "true" : "false");
}

std::vector<std::string> Settings::protectedGames() const {
    auto value = readValue(file, "ProtectedGames");
    if (!value) {
        value = readValue(legacy, "ProtectedGames");
    }
    std::istringstream input(value.value_or(""));
    std::vector<std::string> games;
    for (std::string game; std::getline(input, game, ',');) {
        if (!trimmed(game).empty()) {
            games.emplace_back(trimmed(game));
        }
    }
    return games;
}
} // namespace drink
