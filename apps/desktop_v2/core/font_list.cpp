// SPDX-License-Identifier: Apache-2.0
#include "font_list.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <set>

#include "openstitch/lettering/font.hpp"

namespace openstitch::desktop_v2 {

namespace fs = std::filesystem;

namespace {

std::string envVar(const char* name) {
#ifdef _MSC_VER
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name) != 0 || value == nullptr) {
        return {};
    }
    std::string out(value);
    std::free(value);
    return out;
#else
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string();
#endif
}

std::string lower(std::string s) {
    std::ranges::transform(s, s.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string utf8(const fs::path& p) {
    const auto u8 = p.u8string();
    return {u8.begin(), u8.end()};
}

bool isFontFile(const fs::path& p) {
    const auto ext = lower(utf8(p.extension()));
    return ext == ".ttf" || ext == ".otf" || ext == ".ttc";
}

} // namespace

std::vector<fs::path> defaultFontDirs() {
    std::vector<fs::path> dirs;
    if (const auto dir = envVar("OPENSTITCH_FONTS_DIR"); !dir.empty()) {
        dirs.emplace_back(dir);
    }
#ifdef _WIN32
    const auto windir = envVar("WINDIR");
    dirs.emplace_back(fs::path(windir.empty() ? "C:\\Windows" : windir) / "Fonts");
    if (const auto local = envVar("LOCALAPPDATA"); !local.empty()) {
        dirs.emplace_back(fs::path(local) / "Microsoft" / "Windows" / "Fonts");
    }
#else
    dirs.emplace_back("/usr/share/fonts/truetype");
    if (const auto home = envVar("HOME"); !home.empty()) {
        dirs.emplace_back(fs::path(home) / ".fonts");
    }
#endif
    dirs.emplace_back(fs::path("resources") / "fonts");
    return dirs;
}

std::vector<FontChoice> listFonts(const std::vector<fs::path>& dirs) {
    std::vector<FontChoice> out;
    std::set<std::string> seenFiles;
    for (const auto& dir : dirs) {
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) {
            continue;
        }
        std::vector<fs::path> files;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->is_regular_file(ec) && isFontFile(it->path())) {
                files.push_back(it->path());
            }
        }
        std::ranges::sort(files);
        for (const auto& file : files) {
            const auto key = lower(utf8(fs::absolute(file, ec).lexically_normal()));
            if (!seenFiles.insert(key).second) {
                continue;
            }
            for (const auto& faceInfo : lettering::inspect_font_file(file)) {
                if (faceInfo.family.empty()) {
                    continue;
                }
                std::string label = faceInfo.family;
                if (!faceInfo.style.empty() && lower(faceInfo.style) != "regular") {
                    label += " " + faceInfo.style;
                }
                out.push_back({std::move(label), utf8(file), faceInfo.face_index});
            }
        }
    }
    std::ranges::stable_sort(out, [](const FontChoice& a, const FontChoice& b) {
        const auto la = lower(a.label);
        const auto lb = lower(b.label);
        return la != lb ? la < lb : a.file < b.file;
    });
    // Un même nom (copie utilisateur d'une police système, par exemple) : la première suffit.
    const auto dup = std::ranges::unique(out, [](const FontChoice& a, const FontChoice& b) {
        return lower(a.label) == lower(b.label);
    });
    out.erase(dup.begin(), dup.end());
    return out;
}

int indexOfFont(const std::vector<FontChoice>& fonts, const std::string& file, int face) {
    if (file.empty()) {
        return -1;
    }
    std::error_code ec;
    const auto want = lower(utf8(
        fs::absolute(fs::path(std::u8string(file.begin(), file.end())), ec).lexically_normal()));
    for (std::size_t i = 0; i < fonts.size(); ++i) {
        const auto& f = fonts[i];
        const auto have =
            lower(utf8(fs::absolute(fs::path(std::u8string(f.file.begin(), f.file.end())), ec)
                           .lexically_normal()));
        if (f.face == face && have == want) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

} // namespace openstitch::desktop_v2
