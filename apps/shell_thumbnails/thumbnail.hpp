// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openstitch/core/error.hpp"

// Vignette d'un fichier de broderie (projet .osp ou fichier machine), sans API Windows ni COM :
// des octets non fiables entrent, une petite image sort. L'enveloppe COM est dans dll.cpp.
namespace openstitch::shell_thumbnails {

// Bornes : le code s'exécute pour l'Explorateur, sur des fichiers que l'utilisateur n'a même pas
// ouverts. Au-delà, pas de vignette (l'Explorateur garde l'icône normale).
inline constexpr std::size_t kMaxProjectBytes = std::size_t{256} * 1024 * 1024;
inline constexpr std::size_t kMaxMachineBytes = std::size_t{16} * 1024 * 1024;
inline constexpr std::size_t kMaxCommands = 1'000'000;
inline constexpr int kMinSize = 16;
inline constexpr int kMaxSize = 1024;
// Large : une vignette réussie est mise en cache par Windows, un échec serait retenté à chaque
// affichage du dossier.
inline constexpr std::chrono::milliseconds kTimeBudget{30'000};

// Image carrée opaque : RGBA 8 bits, lignes de haut en bas.
struct Thumbnail {
    int size{0};
    std::vector<std::uint8_t> rgba;
};

// "osp" ou identifiant du registre des formats machine ; vide si le fichier n'est pas reconnu. La
// signature du contenu l'emporte sur l'extension de `file_name` (qui peut être vide).
[[nodiscard]] std::string detect_format(std::span<const std::uint8_t> bytes,
                                        std::string_view file_name);

// Dessin brodé centré sur un fond clair, `size` pixels de côté (ramené dans [kMinSize ;
// kMaxSize]). Le calcul des points d'un projet est abandonné après `budget`.
[[nodiscard]] Result<Thumbnail> render_thumbnail(std::span<const std::uint8_t> bytes,
                                                 std::string_view file_name, int size,
                                                 std::chrono::milliseconds budget = kTimeBudget);

} // namespace openstitch::shell_thumbnails
