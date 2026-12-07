// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "openstitch/core/error.hpp"
#include "openstitch/core/task_control.hpp"
#include "openstitch/core/units.hpp"
#include "openstitch/geometry/path.hpp"
#include "openstitch/segmentation/segmentation.hpp"

namespace openstitch::vectorization {

struct VectorizeOptions {
    Millimeters mm_per_px{25.4 / 96.0}; // résolution de travail de l'image
    // Appliquée seulement si `simplify_polygons` : par défaut les polygones suivent les
    // frontières exactes des pixels.
    Micrometers simplify_tolerance{200};
    // > 0 : contours ajustés en courbes de Bézier (voir `fit_pixel_curves`). 0 : polygones exacts.
    Micrometers curve_tolerance{0};
    const segmentation::DetailMask* detail_mask{nullptr};
    double detail_tolerance_factor{0.5};
    bool simplify_polygons{false}; // voir `simplify_pixel_contours` ; sans effet avec les courbes
};

// Index des pixels de chaque région, construit en UNE passe sur `labels` (tri par comptage ;
// pixels de chaque région en ordre de balayage). Permet à `vectorize_region` de ne toucher que
// les pixels de la région au lieu de balayer l'image deux fois (HP-PERF-024). Lecture seule
// après construction : partageable entre fils. Invalide si la segmentation change.
class RegionPixelIndex {
public:
    explicit RegionPixelIndex(const segmentation::Segmentation& seg);
    [[nodiscard]] bool matches(const segmentation::Segmentation& seg) const;
    // Indices linéaires (y*width+x) des pixels portant `label` (slot+1) ; vide si absent ou 0.
    [[nodiscard]] std::span<const std::uint32_t> pixels(std::uint32_t label) const;

private:
    int width_{0};
    int height_{0};
    std::size_t labelCount_{0};
    std::vector<std::uint32_t> offsets_;
    std::vector<std::uint32_t> pixels_;
};

// Union exacte des surfaces des pixels, aux arrondis près de la conversion
// en µm (origine au centre de l'image, Y vers le haut).
// Une région en plusieurs morceaux produit plusieurs PathSet.
[[nodiscard]] Result<std::vector<geometry::PathSet>>
vectorize_region(const segmentation::Segmentation& seg, RegionId id,
                 const VectorizeOptions& options);

// Variante coopérative : aucune géométrie partielle n’est retournée après annulation.
// Le contexte par défaut de l’API historique conserve exactement les mêmes résultats.
[[nodiscard]] Result<std::vector<geometry::PathSet>>
vectorize_region(const segmentation::Segmentation& seg, RegionId id,
                 const VectorizeOptions& options, const TaskContext& task);

// Même résultat que la variante sans index, mais O(pixels de la région) au lieu de O(image).
[[nodiscard]] Result<std::vector<geometry::PathSet>>
vectorize_region(const segmentation::Segmentation& seg, RegionId id,
                 const VectorizeOptions& options, const TaskContext& task,
                 const RegionPixelIndex& index);

// Vectorise plusieurs régions EN PARALLÈLE (`parallel_for`) : `out[i]` est le résultat de
// `vectorize_region(seg, ids[i], options)`, exactement. Chaque région est indépendante et la
// segmentation n'est que lue : le résultat ne dépend ni du nombre de fils ni de leur
// ordonnancement. À préférer à une boucle sur `vectorize_region` dès qu'il y a plusieurs régions.
[[nodiscard]] std::vector<Result<std::vector<geometry::PathSet>>>
vectorize_regions(const segmentation::Segmentation& seg, const std::vector<RegionId>& ids,
                  const VectorizeOptions& options);

// Annulation et progression par région terminée ; out[i] conserve l’ordre de ids.
[[nodiscard]] std::vector<Result<std::vector<geometry::PathSet>>>
vectorize_regions(const segmentation::Segmentation& seg, const std::vector<RegionId>& ids,
                  const VectorizeOptions& options, const TaskContext& task);

// Remplace chaque contour de pixels par des courbes de Bézier à au plus `tolerance` près. Une
// forme que les courbes déformeraient (trait fin, petit détail) est essayée avec une tolérance
// plus faible, puis laissée exacte. `tolerance` <= 0 : sans effet.
void fit_pixel_curves(std::vector<geometry::PathSet>& sets, Micrometers tolerance,
                      Millimeters mm_per_px);

// Réduit les nœuds de chaque contour de pixels (Douglas-Peucker, écart au plus `tolerance`). Une
// forme que cela couperait ou déformerait est essayée avec une tolérance plus faible, puis
// laissée exacte. `tolerance` <= 0 : sans effet.
void simplify_pixel_contours(std::vector<geometry::PathSet>& sets, Micrometers tolerance,
                             Millimeters mm_per_px);

// Géométrie temporaire pour le calcul de lignes médianes uniquement. Le contour
// passe par les centres des cellules, avec une simplification bornée, afin de
// ne pas injecter les marches d'escalier dans le squelette. Les traits sans aire
// sont traités directement sur le masque par le moteur de contours.
// Ne jamais utiliser cette fonction pour créer les vecteurs source éditables.
[[nodiscard]] std::vector<Result<std::vector<geometry::PathSet>>>
centerline_analysis_regions(const segmentation::Segmentation& seg, const std::vector<RegionId>& ids,
                            Millimeters mm_per_px, Micrometers tolerance);

// Le contour `current` d'un objet n'est-il que le contour brut `raw` de sa région, épaissi par le
// recouvrement des tatamis voisins ? Vrai seulement si `current` est plus grand que `raw` (de
// plus de 3 %) ET si l'écart entre les deux tient dans une bande fine (`max_band` de large sur le
// périmètre de `raw`), dans les deux sens. Une fusion, une union ou une retouche de forme
// ajoute/retire une surface bien plus grande qu'une bande : le contour est alors voulu par
// l'utilisateur et ne doit JAMAIS être remplacé par celui de la région d'origine (défaut :
// « après fusion de deux zones, le satin revient à la forme première »).
[[nodiscard]] bool is_overlap_grown_contour(const std::vector<geometry::PathSet>& current,
                                            const std::vector<geometry::PathSet>& raw,
                                            Micrometers max_band = Micrometers{1250});

} // namespace openstitch::vectorization
