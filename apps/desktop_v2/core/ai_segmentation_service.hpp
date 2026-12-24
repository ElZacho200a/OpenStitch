// SPDX-License-Identifier: Apache-2.0
#pragma once

// Desktop V2 -- segmentation assistée par IA de l'image source, sans Qt. Un backend déclaré dans
// les réglages IA (`openstitch.ai.backends/1`) propose des masques par FORME ; chaque forme est
// ensuite subdivisée par COULEUR (quantification CIELAB, le même algorithme que la segmentation
// classique). Aucun échec n'est silencieux : backend absent, en échec ou sans masque => repli
// EXPLICITE sur la segmentation couleur classique (CIELAB), avec la raison dans `notice`.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openstitch/ai_segmentation/backend_registry.hpp"
#include "openstitch/core/error.hpp"
#include "openstitch/core/task_control.hpp"
#include "openstitch/document/project.hpp"
#include "openstitch/segmentation/segmentation.hpp"

namespace openstitch::desktop_v2 {

// Moteur « sans IA » : segmentation couleur CIELAB seule.
inline constexpr const char* kAiEngineClassical = "classical";

struct AiSegmentationRequest {
    // "" = backend préféré des réglages ; kAiEngineClassical = CIELAB sans IA ; sinon un `id`.
    std::string engine;
    // Fichier `openstitch.ai.backends/1` ; vide = variable OPENSTITCH_AI_BACKENDS.
    std::filesystem::path settings_file;
    // Dossier de travail des tâches ; vide = dossier temporaire du système.
    std::filesystem::path job_root;
    // Subdivise chaque forme retenue par couleur (CIELAB). Sans cela : formes IA telles quelles.
    bool refine_by_color{true};
    int max_colors{8};
    int min_region_px{16};
    // Dessin demandé pour lui-même (« Vecteurs ») : peu fidèle, il est rendu avec un avertissement
    // au lieu d'être jeté. La mesure ne sépare pas un raté d'un bon dessin aux teintes simplifiées.
    bool keep_poor_drawing{false};
    // Nettoyage topologique (aires physiques en mm²).
    double min_island_mm2{0.3};
    double min_hole_mm2{0.3};
    // Options transmises au backend (vide = non transmis).
    std::string profile;
    int max_resolution{0};
    // Aperçu progressif rendu par le backend (octets PNG), appelé depuis le fil de calcul : la
    // fonction doit rester sûre vis-à-vis des fils (pas d'accès direct à l'interface).
    std::function<void(std::vector<std::uint8_t>)> on_preview;
    // Étape annoncée par le backend (« starting_server », « loading_model »…), depuis le fil de
    // calcul, avec la même contrainte.
    std::function<void(std::string)> on_stage;
};

// Part de l'image mal redessinée (mesure `quality.bad_fraction` du backend) au-delà de laquelle
// des RÉGIONS sont refusées au profit de la segmentation couleur (cf. `keep_poor_drawing`). Mesure
// du 2026-12-15 (unlimited-svg) : dessin réussi 0,6-2,5 %, dessin raté 22-25 %.
inline constexpr double kPoorFidelity = 0.12;

struct AiSegmentationOutcome {
    segmentation::Segmentation segmentation;
    bool used_backend{false}; // faux = segmentation couleur classique
    std::string engine_label; // moteur qui a réellement répondu
    std::string notice;       // repli, découpe couleur impossible, modèle utilisé… (français)
    std::size_t mask_count{0};
    // Dessin vectoriel du backend (SVG dont la vue couvre l'image de travail), vide s'il n'en
    // fournit pas : le Studio peut l'importer directement en objets plutôt qu'en régions.
    std::string svg_layers;
    bool approximate{false};        // dessin au-delà de `kPoorFidelity`, rendu parce que demandé
    std::string approximate_notice; // l'écart mesuré, en clair (aussi contenu dans `notice`)
    int working_width{0};           // taille de l'image de travail envoyée au backend (pixels)
    int working_height{0};
};

// `source` : image source + pile d'opérations (l'image de travail est celle envoyée au backend).
// `factory` : fabrique de transport (processus réels par défaut ; faux dans les tests).
[[nodiscard]] Result<AiSegmentationOutcome>
segmentWithAi(const document::ImageSource& source, const AiSegmentationRequest& request,
              const TaskContext& task,
              const ai_segmentation::TransportFactory& factory =
                  ai_segmentation::process_transport_factory());

// --- Objet cliqué (SEG-ENTITY-01 L7) ---------------------------------------------------------
// Des clics sur l'image (1 = inclure, 0 = exclure) -> les masques candidats que le backend propose
// pour CET objet (SAM 2 : trois, du plus fin au plus large). Pas de repli couleur : sans backend
// qui accepte les clics, une erreur dit quoi installer.
struct ObjectPickRequest {
    std::string engine; // "" = backend préféré des réglages
    std::filesystem::path settings_file;
    std::filesystem::path job_root;
    std::vector<std::array<int, 2>> points; // pixels de l'image de travail
    std::vector<int> labels;                // 1 = inclure, 0 = exclure
};

struct ObjectCandidate {
    std::vector<std::uint8_t> mask; // largeur * hauteur, 1 = dans l'objet
    std::size_t area{0};
    std::optional<double> confidence; // rapportée par le modèle, jamais inventée
};

struct ObjectPickOutcome {
    int width{0};
    int height{0};
    std::vector<ObjectCandidate> candidates; // du plus petit au plus grand
    std::size_t suggested{0};                // candidat de meilleure confiance rapportée
    std::string engine_label;
};

// Worker IA GARDÉ OUVERT entre deux clics : seul le premier paie le démarrage et le chargement du
// modèle (SAM 2 : ~20 s), les suivants ne recalculent que l'image et les masques. Un appel à la
// fois (verrou) ; un autre backend demandé ferme l'ancien ; un worker tombé (plantage, délai) est
// oublié et relancé au clic suivant ; `close()` le libère (mémoire GPU) quand l'outil se ferme.
class ObjectPickSession {
public:
    explicit ObjectPickSession(
        ai_segmentation::TransportFactory factory = ai_segmentation::process_transport_factory());
    ~ObjectPickSession();
    ObjectPickSession(const ObjectPickSession&) = delete;
    ObjectPickSession& operator=(const ObjectPickSession&) = delete;

    [[nodiscard]] Result<ObjectPickOutcome> pick(const document::ImageSource& source,
                                                 const ObjectPickRequest& request,
                                                 const TaskContext& task);
    void close();
    // Lisibles sans verrou depuis le fil d'interface.
    [[nodiscard]] bool isOpen() const { return open_.load(); }
    [[nodiscard]] int starts() const { return starts_.load(); }

private:
    struct State;
    ai_segmentation::TransportFactory factory_;
    std::unique_ptr<State> state_;
    std::atomic<bool> open_{false};
    std::atomic<int> starts_{0};
};

// Un clic isolé (session ouverte puis fermée) : même résultat que `ObjectPickSession::pick`.
[[nodiscard]] Result<ObjectPickOutcome>
pickObjectWithAi(const document::ImageSource& source, const ObjectPickRequest& request,
                 const TaskContext& task,
                 const ai_segmentation::TransportFactory& factory =
                     ai_segmentation::process_transport_factory());

} // namespace openstitch::desktop_v2
