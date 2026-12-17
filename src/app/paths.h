// paths.h - where projects and settings live on disk.

#ifndef HOMEORHESIS_APP_PATHS_H
#define HOMEORHESIS_APP_PATHS_H

#include <cstdlib>
#include <filesystem>
#include <string>

namespace homeorhesis::paths {

inline std::string Home() {
#if defined(_WIN32)
    const char* h = std::getenv("USERPROFILE");
#else
    const char* h = std::getenv("HOME");
#endif
    return h && *h ? h : ".";
}

// Projects and recorded scenarios are plain .json files in here (override: HOMEORHESIS_HOME or the first
// command-line argument, which may be a folder or a project file).
inline std::string ProjectsDir() {
    if (const char* e = std::getenv("HOMEORHESIS_HOME")) {
        if (*e) return e;
    }
    namespace fs = std::filesystem;
    const fs::path fresh = fs::path(Home()) / "Homeorhesis";
    const fs::path legacy = fs::path(Home()) / "DistSim";  // folder used before the rename
    std::error_code ec;
    if (!fs::exists(fresh, ec) && fs::exists(legacy, ec)) return legacy.string();
    return fresh.string();
}

// Files written before the rename say "distsim.project" / "distsim.scenario"; both spellings are accepted.
inline bool FormatIs(const std::string& format, const char* kind) {
    return format == std::string("homeorhesis.") + kind || format == std::string("distsim.") + kind;
}

inline std::string ConfigDir() {
#if defined(_WIN32)
    const char* base = std::getenv("APPDATA");
    std::filesystem::path p = base && *base ? base : Home();
    return (p / "homeorhesis").string();
#else
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    std::filesystem::path p = xdg && *xdg ? std::filesystem::path(xdg) : std::filesystem::path(Home()) / ".config";
    std::error_code ec;
    if (!std::filesystem::exists(p / "homeorhesis", ec) && std::filesystem::exists(p / "distsim", ec))
        return (p / "distsim").string();  // settings from before the rename
    return (p / "homeorhesis").string();
#endif
}

inline std::string SettingsFile() { return (std::filesystem::path(ConfigDir()) / "settings.json").string(); }

}  // namespace homeorhesis::paths

#endif  // HOMEORHESIS_APP_PATHS_H
