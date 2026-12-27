#include "Settings.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unistd.h>

namespace fs = std::filesystem;

static void check(bool condition, const char *message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

static void checkPreferences(const fs::path &root) {
    const auto config = root / "xdg";
    check(::setenv("XDG_CONFIG_HOME", config.c_str(), 1) == 0,
          "private XDG home");
    const auto file = config / "drink/drink.conf";
    const auto legacy = config / "Napolitain/Drink.conf";
    const drink::Settings release(false);
    const drink::Settings dev(true);
    check(release.intervalMinutes() == 0 && !fs::exists(config),
          "no write on first read");
    fs::create_directories(legacy.parent_path());
    std::ofstream(legacy)
        << "[General]\nProtectedGames=org.example.Game, another-game.exe\n";
    const std::vector<std::string> games{"org.example.Game",
                                         "another-game.exe"};
    check(release.protectedGames() == games && dev.protectedGames().empty(),
          "legacy game list");
    check(release.saveInterval(75) && dev.saveInterval(45),
          "store independent preferences");
    check(release.automaticUpdates() && release.saveAutomaticUpdates(false) &&
              !drink::Settings(false).automaticUpdates() &&
              dev.automaticUpdates(),
          "persist the opt-out for the release only");
    check(drink::Settings(false).intervalMinutes() == 75 &&
              drink::Settings(true).intervalMinutes() == 45,
          "reread preferences");
    check(release.protectedGames() == games,
          "interval save preserved old games");
    check(
        release.saveInterval(60) && !release.automaticUpdates() &&
            release.saveAutomaticUpdates(true) &&
            drink::Settings(false).automaticUpdates(),
        "an interval edit preserves the opt-out and checks can be re-enabled");
    std::ofstream(file) << "# local\n[General]\nIntervalMinutes = 75x\n"
                           "ProtectedGames = My Game, , other "
                           "\r\n[Other]\nIntervalMinutes=15\n";
    check(release.intervalMinutes() == 0 && release.saveInterval(90),
          "malformed value");
    check(release.protectedGames() ==
                  std::vector<std::string>{"My Game", "other"} &&
              release.intervalMinutes() == 90,
          "new games override old list");
    std::ifstream saved(file);
    const std::string contents{std::istreambuf_iterator<char>(saved), {}};
    check(contents.starts_with("# local\n") &&
              contents.ends_with("[Other]\nIntervalMinutes=15\n"),
          "preserved comments and unrelated section");
    std::ofstream(file) << "[General]\nProtectedGames=\n";
    check(release.saveInterval(60) && release.protectedGames().empty(),
          "explicitly empty list");
    fs::rename(file, root / "managed");
    fs::create_symlink(root / "managed", file);
    check(!release.saveInterval(30) && fs::is_symlink(file) &&
              release.intervalMinutes() == 60,
          "leave managed links intact");
}

int main() {
    const auto root = fs::temp_directory_path() /
                      ("drink-settings-" + std::to_string(::getpid()));
    check(fs::create_directory(root), "private directory");
    checkPreferences(root);
    check(::setenv("HOME", root.c_str(), 1) == 0 &&
              ::setenv("XDG_CONFIG_HOME", "relative", 1) == 0,
          "private home");
    check(drink::Settings(false).saveInterval(45) &&
              fs::exists(root / ".config/drink/drink.conf"),
          "ignore a relative XDG home");
    check(::unsetenv("HOME") == 0 && !drink::Settings(false).saveInterval(60),
          "no writes without an absolute config location");
    fs::remove_all(root);
}
