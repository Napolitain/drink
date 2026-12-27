#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace drink {
// Linux user preferences shared by desktop adapters. Only the scheduler
// decides which interval values are supported.
class Settings {
public:
    explicit Settings(bool development);
    [[nodiscard]] std::uint32_t intervalMinutes() const;
    [[nodiscard]] bool saveInterval(std::uint32_t minutes) const;
    [[nodiscard]] bool automaticUpdates() const;
    [[nodiscard]] bool saveAutomaticUpdates(bool enabled) const;
    [[nodiscard]] std::vector<std::string> protectedGames() const;

private:
    std::filesystem::path file;
    std::filesystem::path legacy;
};
} // namespace drink
