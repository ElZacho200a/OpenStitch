// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

#include "openstitch/core/error.hpp"
#include "openstitch/document/object_fragment.hpp"
#include "openstitch/document/project.hpp"

namespace openstitch::project_io {

// Version courante du schéma du format projet .osp (ADR-009).
// v1 -> v2 : le satin porte des barreaux (rungs) et le projet un cadre (canvas).
// v2 -> v3 : un objet de broderie peut porter des retouches manuelles
// (`overrides`/`editedFingerprint`/`editedPointCount`, ADR-014, Lot 8.1) --
// changement de nature du fichier (les points ne sont plus purement dérivés
// pour un objet retouché), pas seulement un nouveau champ de finition.
// v3 -> v4 : les satins séparent `maxWidth` (seuil doux/avertissement) de
// `maxWidthHard` (plafond géométrique du corridor). Lecture tolérante :
// champ absent -> 48 mm.
// v5 -> v6 : un objet de broderie peut référencer un fil de nuancier
// (`thread` : `{chart, code}`, HP-THR-004). Migration : champ absent -> aucun
// fil (couleur libre), `rgb` reste la source de rendu.
// v5 -> v6 : objets texte (lettrage, HP-TXT-001) : clé `textObjects` et
// `textOwner` sur les objets vectoriels. Un lecteur v5 ne peut pas ignorer
// ces lettres sans perdre l'éditabilité du texte : il refuse le fichier v6.
// Lecture rétrocompatible : un fichier v1..v5 se charge (champs absents
// remplacés par leurs valeurs par défaut).
inline constexpr int kSchemaVersion = 6;

// v6 -> v7 (2026-10-15) : méthode de l'auto-satin (clé `strategy` : `parallel_sweep` ou
// `medial_axis`, et `sweepAngle`). Un lecteur v6 ignorerait la clé et régénérerait un AUTRE
// satin à l'export : le fichier n'est donc écrit en v7 QUE s'il contient une méthode autre que
// le squelette ; sinon il reste en v6 et lisible par les versions précédentes.
inline constexpr int kSchemaVersionAutoSatinStrategy = 7;

// v7 -> v8 : typographie fine d'un texte (`kerningPairs` : crénage manuel par paire, HP-TXT-007 ;
// `ligatures`, HP-TXT-012). Un lecteur v7 ignorerait ces clés et recomposerait le texte AUTREMENT
// à l'édition : le fichier n'est écrit en v8 QUE si un texte porte l'un de ces réglages ; sinon
// il garde sa version antérieure, octet pour octet.
inline constexpr int kSchemaVersionTextTypography = 8;

// v8 -> v9 : calques du document (clé `calques` et `calque` sur les objets vectoriels,
// HP-OBJ-024). Un lecteur v8 ignorerait les calques et coudrait dans un AUTRE ordre : le fichier
// n'est écrit en v9 QUE s'il définit des calques ; sinon il garde sa version antérieure, octet
// pour octet.
inline constexpr int kSchemaVersionCalques = 9;

// Plus récente version que cette version sait lire.
inline constexpr int kSchemaVersionImageSources = 10;
inline constexpr int kMaxReadableSchemaVersion = kSchemaVersionImageSources;

// Enregistre le projet dans une archive .osp (ZIP : project.json + image
// originale PNG + carte de segmentation binaire). Écriture atomique :
// fichier temporaire puis renommage — un crash pendant l'écriture ne
// corrompt jamais le fichier existant.
[[nodiscard]] Result<void> save_project(const std::filesystem::path& path,
                                        const document::Project& project);

// Informations de chargement : version du schéma du fichier lu. Un fichier
// plus ancien que kSchemaVersion est migré en mémoire (migrated == true).
struct LoadInfo {
    int fileVersion = 0;
    bool migrated = false;
};

// `info` (optionnel) reçoit la version lue et l'indicateur de migration.
// Ne lève jamais d'exception : un JSON valide mais de structure invalide
// ressort en Result d'erreur (InvalidFile).
[[nodiscard]] Result<document::Project> load_project(const std::filesystem::path& path,
                                                     LoadInfo* info = nullptr);

// Projet lu depuis les octets d'un .osp, sans fichier ni écriture, pour le DESSINER seulement
// (vignettes de l'Explorateur) : les objets et leurs réglages suffisent à `effective_sequence`.
// Images, étiquettes de segmentation et masques ne sont pas décompressés et manquent au résultat :
// ne jamais réenregistrer ce projet. project.json est borné à `kMaxDesignJsonBytes`.
inline constexpr std::int64_t kMaxDesignJsonBytes = std::int64_t{64} * 1024 * 1024;
[[nodiscard]] Result<document::Project> load_project_design(std::span<const std::uint8_t> archive);

// Chemin de la copie de sécurité d'un fichier migré : `<nom>.v<N>.osp.bak`.
[[nodiscard]] std::filesystem::path migration_backup_path(const std::filesystem::path& path,
                                                          int fromVersion);

// Copie `path` vers migration_backup_path(path, fromVersion) si la copie
// n'existe pas encore (à appeler avant d'écraser un fichier migré).
[[nodiscard]] Result<void> backup_before_migrated_save(const std::filesystem::path& path,
                                                       int fromVersion);

// --- Presse-papiers (HP-OBJ-002) ---------------------------------------------
// Type MIME du fragment d'objets copié : du JSON au schéma du `.osp`, lisible par
// une autre instance d'OpenStitch.
inline constexpr const char* kFragmentMimeType = "application/x-openstitch-objects+json";

// Sérialise un fragment (objets vectoriels + broderies qui en dépendent) avec le
// même schéma que le projet : paramètres, fil, retouches manuelles compris.
// Déterministe (mêmes objets -> même texte).
[[nodiscard]] std::string fragment_to_json(const document::ObjectFragment& fragment);

// Relit un fragment. Ne lève jamais d'exception : texte quelconque, JSON d'une
// autre nature, version de schéma plus récente ou broderie sans vecteur source
// dans le fragment -> Result d'erreur (InvalidFile).
[[nodiscard]] Result<document::ObjectFragment> fragment_from_json(std::string_view text);

} // namespace openstitch::project_io
