// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "openstitch/stitch/sequence.hpp"

namespace openstitch::stitch_generation {

// Emprise cousue d'une suite de commandes, sur une grille grossière (0,25 mm) élargie de `radius`.
// Sert à décider si deux morceaux peuvent changer d'ordre : s'ils se touchent, l'ordre se voit et
// doit rester. Volontairement large (jamais un « ne se touche pas » à tort).
struct Footprint {
    std::int32_t cx0{0}, cy0{0}, cw{0}, ch{0};
    std::vector<std::uint8_t> bits; // vide : rien de cousu

    [[nodiscard]] bool empty() const { return bits.empty(); }
};

[[nodiscard]] Footprint build_footprint(const std::vector<stitch::StitchCommand>& cmds,
                                        std::size_t begin, std::size_t end, double radius_um);

[[nodiscard]] bool footprints_touch(const Footprint& a, const Footprint& b);

} // namespace openstitch::stitch_generation
