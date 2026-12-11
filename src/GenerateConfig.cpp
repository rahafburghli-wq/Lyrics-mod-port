#include "LyricsConfig.hpp"

#include <filesystem>
#include <iostream>

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "usage: lyrics_config_gen <mod-package-dir>\n";
        return 2;
    }

    const std::filesystem::path packageDir(argv[1]);
    const auto configDir = packageDir / "config";
    pl::config::ConfigFile<showthelyrics::LyricsConfig> config(
        showthelyrics::LyricsConfig{},
        configDir / "config.json",
        configDir / "config.schema.json");

    if (!config.save()) {
        std::cerr << "failed to write " << config.configPath() << '\n';
        return 1;
    }
    if (!config.writeSchema()) {
        std::cerr << "failed to write " << config.schemaPath() << '\n';
        return 1;
    }

    std::cout << "Generated " << config.configPath() << '\n';
    std::cout << "Generated " << config.schemaPath() << '\n';
    return 0;
}
