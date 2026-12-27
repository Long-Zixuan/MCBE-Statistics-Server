#pragma once

#include <filesystem>
#include <string>
#include <windows.h>

namespace Global {
    inline HMODULE hModule{};

    // LeviLamina mod directories: <mods>/lmss/config and <mods>/lmss/data.
    inline std::filesystem::path configDir;
    inline std::filesystem::path dataDir;

    inline std::string GetConfigPath() { return configDir.string(); }
    inline std::string GetDataPath() { return dataDir.string(); }
}
