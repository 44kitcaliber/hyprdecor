#pragma once

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace StateFile {
    inline std::filesystem::path path(std::string_view name) {
        const char* state = std::getenv("XDG_STATE_HOME");
        const char* home  = std::getenv("HOME");
        const auto  root  = state && *state ? std::filesystem::path{state}
                                            : std::filesystem::path{home ? home : "/tmp"} / ".local/state";
        return root / "hyprdecor" / name;
    }

    template <typename Write>
    inline void saveAtomic(const std::filesystem::path& target, Write&& write) {
        const auto      temp = std::filesystem::path{target}.concat(".new");
        std::error_code ec;
        std::filesystem::create_directories(target.parent_path(), ec);
        {
            std::ofstream out(temp, std::ios::trunc);
            write(out);
            if (!out)
                return;
        }
        std::filesystem::rename(temp, target, ec);
    }
}
