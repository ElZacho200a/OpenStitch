// SPDX-License-Identifier: Apache-2.0
#pragma once

// Adaptateur Qt Quick des colonnes satin (famille G) : création par barreaux, nœuds des rails A/B
// (déplacer, insérer), barreaux de correspondance (ajouter, déplacer, supprimer, insérer entre),
// diagnostic de satinabilité. Aucune logique métier : services `satin_column` du coeur, chaque
// action est UNE `ICommand` annulable. Coordonnées en mm « modèle » (Y vers le haut).

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <cstdint>
#include <optional>
#include <vector>

#include "satin_column.hpp"
#include "studio_controller.hpp"

namespace openstitch::desktop_v2::studio {

class SatinController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString objectId READ objectId NOTIFY changed)
    Q_PROPERTY(bool isSatin READ isSatin NOTIFY changed)
    Q_PROPERTY(bool isAutoSatin READ isAutoSatin NOTIFY changed)
    Q_PROPERTY(bool isGuidedSatin READ isGuidedSatin NOTIFY changed)
    Q_PROPERTY(bool hasGuidedPath READ hasGuidedPath NOTIFY changed)
    Q_PROPERTY(QString guidedSatinDisabledReason READ guidedSatinDisabledReason NOTIFY changed)
    Q_PROPERTY(int railNodesA READ railNodesA NOTIFY changed)
    Q_PROPERTY(int railNodesB READ railNodesB NOTIFY changed)
    Q_PROPERTY(int rungCount READ rungCount NOTIFY changed)
    Q_PROPERTY(bool clean READ clean NOTIFY changed)
    Q_PROPERTY(QString diagnosis READ diagnosis NOTIFY changed)
    Q_PROPERTY(QVariantMap diagnosisInfo READ diagnosisInfo NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(bool lastOk READ lastOk NOTIFY messageChanged)
public:
    explicit SatinController(StudioController& studio, QObject* parent = nullptr);
    ~SatinController() override;

    [[nodiscard]] QString objectId() const;
    [[nodiscard]] bool isSatin() const { return railA_ > 0; }
    [[nodiscard]] bool isAutoSatin() const { return autoStrategy_.has_value(); }
    [[nodiscard]] bool isGuidedSatin() const {
        return autoStrategy_ == document::AutoSatinStrategy::Guided;
    }
    [[nodiscard]] bool hasGuidedPath() const { return hasGuidedPath_; }
    [[nodiscard]] QString guidedSatinDisabledReason() const;
    Q_INVOKABLE bool useGuidedStrategy();
    [[nodiscard]] int railNodesA() const { return railA_; }
    [[nodiscard]] int railNodesB() const { return railB_; }
    [[nodiscard]] int rungCount() const { return rungs_; }
    [[nodiscard]] bool clean() const { return diagnosis_.clean(); }
    [[nodiscard]] QString diagnosis() const;
    [[nodiscard]] QVariantMap diagnosisInfo() const;
    [[nodiscard]] QString message() const { return message_; }
    [[nodiscard]] bool lastOk() const { return ok_; }

    // Barreaux : [{ax, ay, bx, by}].
    Q_INVOKABLE [[nodiscard]] QVariantList rungs() const;
    // Création : au moins deux barreaux {ax, ay, bx, by}. Rend l'identifiant créé ("" si refus) et
    // sélectionne le nouveau satin.
    Q_INVOKABLE QString createFromRungs(const QVariantList& rungs);

    Q_INVOKABLE bool moveRailNode(const QString& side, int node, double xMm, double yMm);
    Q_INVOKABLE bool insertRailNode(const QString& side, int segment, double t);
    Q_INVOKABLE bool removeRailNode(const QString& side, int node);
    // {x, y} du nœud (mm modèle), vide si inconnu.
    Q_INVOKABLE [[nodiscard]] QVariantMap railNodePosition(const QString& side, int node) const;
    // Pourquoi l'objet ne se modifie pas (objet ou calque verrouillé) ; vide s'il est libre.
    [[nodiscard]] QString lockedReason() const;
    Q_INVOKABLE bool addRung(int index, double ax, double ay, double bx, double by);
    Q_INVOKABLE bool insertRungBetween(int index);
    Q_INVOKABLE bool moveRung(int index, double ax, double ay, double bx, double by);
    Q_INVOKABLE bool removeRung(int index);
    // Suggestions du moteur : -1 si aucune. Propriétés : le panneau les LIT (une fonction lue sans
    // parenthèses en QML vaut NaN : un bouton restait grisé, l'autre visait toujours le premier
    // vide).
    Q_PROPERTY(int widestGap READ widestGap NOTIFY changed)
    Q_PROPERTY(int redundantRungIndex READ redundantRungIndex NOTIFY changed)
public:
    [[nodiscard]] int widestGap() const { return widestGap_; }
    [[nodiscard]] int redundantRungIndex() const { return redundantRung_; }
    // Guides de direction et lignes de rupture du remplissage sélectionné (-1 : pas directionnel).
    // `points` : [{x, y}] en mm modèle ; un tatami est converti au premier tracé (même étape).
    Q_PROPERTY(int guideCount READ guideCount NOTIFY changed)
    Q_PROPERTY(int breakLineCount READ breakLineCount NOTIFY changed)
public:
    [[nodiscard]] int guideCount() const { return guides_; }
    [[nodiscard]] int breakLineCount() const { return breaks_; }
    Q_INVOKABLE bool addGuide(const QVariantList& points, bool isBreak);
    Q_INVOKABLE bool clearGuides(bool breakLines);
    // Tableau de courbes centrales : [[{x,y}, ...], ...] en mm modèle.
    Q_INVOKABLE [[nodiscard]] QVariantList autoSatinGuidePaths() const;
    Q_INVOKABLE bool moveAutoSatinGuidePoint(int guide, int node, double xMm, double yMm);

    // Guides d'un remplissage (directionnel, ou convertible au premier guide).
    Q_PROPERTY(bool canGuideFill READ canGuideFill NOTIFY changed)
public:
    [[nodiscard]] bool canGuideFill() const { return canGuideFill_; }
    // [{nodes: [{x,y}], curve: [{x,y}]}] en mm modèle (guides ou lignes de rupture).
    Q_INVOKABLE [[nodiscard]] QVariantList fillGuideCurves(bool breakLines) const;
    // Indice du guide sous (x, y) à `toleranceMm` près, -1 si aucun ; `preferred` (le guide
    // survolé) l'emporte s'il est lui-même à portée.
    Q_INVOKABLE [[nodiscard]] int fillGuideAt(bool breakLines, double xMm, double yMm,
                                              double toleranceMm, int preferred = -1) const;
    Q_INVOKABLE bool moveFillGuidePoint(bool breakLines, int guide, int node, double xMm,
                                        double yMm);
    Q_INVOKABLE bool removeFillGuide(bool breakLines, int guide);
    // Retire le dernier guide tracé (ou la dernière rupture).
    Q_INVOKABLE bool removeLastFillGuide(bool breakLines);
    Q_INVOKABLE bool autoFillGuides();

    // Barreaux directionnels d'un auto-satin (SATIN-DIR-01) : tracés bord à bord, désignés par
    // leur identifiant stable. Coordonnées en mm modèle ; chaque geste = une étape d'annulation.
    Q_PROPERTY(int directionalBarCount READ directionalBarCount NOTIFY changed)
public:
    [[nodiscard]] int directionalBarCount() const { return dirBars_; }
    // [{id, a:{x,y}, b:{x,y}, automatic, terminal}]
    Q_INVOKABLE [[nodiscard]] QVariantList directionalBars() const;
    // [{id, code, message, where:{x,y}}] : défauts localisés contre la forme source.
    Q_INVOKABLE [[nodiscard]] QVariantList directionalBarIssues() const;
    // Identifiant du barreau sous (x, y) à `toleranceMm` près, 0 si aucun.
    Q_INVOKABLE [[nodiscard]] int directionalBarAt(double xMm, double yMm,
                                                   double toleranceMm) const;
    Q_INVOKABLE bool addDirectionalBar(double ax, double ay, double bx, double by);
    // Affiche les traversées du calcul actuel comme barreaux automatiques éditables ; `replace` :
    // à la place des barreaux existants.
    Q_INVOKABLE bool proposeDirectionalBars(bool replace = false);
    Q_INVOKABLE bool clearDirectionalBars();
    // Glisse un barreau entier : même angle, extrémités reposées sur les bords.
    Q_INVOKABLE bool moveDirectionalBar(int id, double dxMm, double dyMm);
    Q_INVOKABLE bool moveDirectionalBarEnd(int id, bool sideB, double xMm, double yMm);
    Q_INVOKABLE bool reverseDirectionalBar(int id);
    Q_INVOKABLE bool toggleDirectionalBarTerminal(int id);
    Q_INVOKABLE bool removeDirectionalBar(int id);
signals:
    void changed();
    void messageChanged();

private:
    void refresh();
    bool report(const ServiceResult& result, const QString& success);
    bool reportRail(const ServiceResult& result, const QString& success);
    bool refuse(const QString& why);
    bool refuseLocked();
    [[nodiscard]] static std::optional<RailSide> sideOf(const QString& side);

    StudioController& studio_;
    std::uint64_t lastSeenRevision_{~std::uint64_t{0}};
    std::vector<Target> lastSeenSelection_;
    std::uint64_t id_{0};
    int railA_{0};
    int railB_{0};
    int rungs_{0};
    int guides_{-1};
    int breaks_{-1};
    bool canGuideFill_{false};
    int dirBars_{0};
    int widestGap_{-1};
    int redundantRung_{-1};
    std::optional<document::AutoSatinStrategy> autoStrategy_;
    bool hasGuidedPath_{false};
    SatinDiagnosis diagnosis_;
    QString message_;
    bool ok_{true};
};

} // namespace openstitch::desktop_v2::studio
