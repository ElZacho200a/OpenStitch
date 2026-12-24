// SPDX-License-Identifier: Apache-2.0
#pragma once

// Studio -- famille I : gestes de numérisation au canevas (points individuels, axe de fondu, rails
// et barreaux de satin, guides / lignes de rupture). Adaptateur SANS logique métier : les
// contrôleurs de la famille G (PointEditController, FadeController, SatinController) portent toutes
// les mutations (services du coeur, UNE `ICommand` annulable chacune). Pendant un geste, seule la
// surcouche change (aperçu) ; le document n'est muté qu'au relâchement. Les événements du canevas
// arrivent en mm « scène » (Y vers le bas) ; la conversion vers le repère modèle est faite ici, une
// seule fois. La surcouche est de la géométrie groupée (quelques polylignes + un nuage de points),
// jamais un objet QML par point.

#include <QObject>
#include <QString>
#include <QVariantList>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "fade_controller.hpp"
#include "point_edit_controller.hpp"
#include "satin_controller.hpp"
#include "studio_controller.hpp"

namespace openstitch::desktop_v2::studio {

// Élément de surcouche (mm scène).
struct HandleItem {
    // Stop : poignées numérotées des fils d'un fondu, une couleur par point (`colors`), le fil
    // désigné dans `selected`.
    // Guide / GuideHover : guide d'un remplissage (trait fin sur liseré sombre, lisible sur
    // les fils clairs) et guide survolé (trait épais : celui que visent glisser et Maj+clic).
    enum class Kind {
        Line,
        Closed,
        Dots,
        Selected,
        Handle,
        Active,
        Ghost,
        Stop,
        Guide,
        GuideHover
    };
    Kind kind{Kind::Line};
    std::vector<ScenePoint> points;
    std::vector<QString> colors{};
    int selected{-1};
};

class DigitizeGestures : public QObject {
    Q_OBJECT
    // "", "points", "fade", "satin", "guide", "guided", "break", "rungs", "bars".
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(bool capturesMouse READ capturesMouse NOTIFY modeChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY overlayChanged)
    Q_PROPERTY(QString hint READ hint NOTIFY modeChanged)
    // Résultat du dernier geste (vide dès le suivant) ; `messageOk` faux : refus ou défaut.
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(bool messageOk READ messageOk NOTIFY messageChanged)
    // Mesure du geste en cours (angle, longueur…) et point du modèle (mm) auprès duquel la lire.
    Q_PROPERTY(QString info READ info NOTIFY overlayChanged)
    Q_PROPERTY(QVariantMap infoPoint READ infoPoint NOTIFY overlayChanged)
    Q_PROPERTY(int pendingRungs READ pendingRungs NOTIFY overlayChanged)
public:
    DigitizeGestures(StudioController& studio, PointEditController& points, FadeController& fade,
                     SatinController& satin, QObject* parent = nullptr);

    [[nodiscard]] QString mode() const { return mode_; }
    void setMode(const QString& mode);
    [[nodiscard]] bool capturesMouse() const { return !mode_.isEmpty(); }
    [[nodiscard]] bool busy() const { return drag_ != Drag::None; }
    [[nodiscard]] QString hint() const;
    [[nodiscard]] QString message() const { return message_; }
    [[nodiscard]] bool messageOk() const { return messageOk_; }
    [[nodiscard]] int pendingRungs() const { return static_cast<int>(rungs_.size()); }

    // --- Événements du canevas (mm scène, échelle en px/mm) --------------------------------------
    bool press(double x, double y, double pxPerMm, Qt::KeyboardModifiers mods);
    void move(double x, double y, Qt::KeyboardModifiers mods);
    void release(double x, double y, Qt::KeyboardModifiers mods);
    // Entrée valide les barreaux en attente, Suppr efface les points choisis ou le barreau visé,
    // Échap annule. Vrai si l'outil a pris la touche : le raccourci Suppr de la fenêtre passe
    // avant le canevas et doit donc demander ici d'abord.
    Q_INVOKABLE bool keyPress(int key);
    // Survol sans bouton (outils de guides) : montre les nœuds du guide sous le pointeur.
    void hover(double x, double y, double pxPerMm);
    // Annule le geste en cours (ou les barreaux en attente) sans rien muter ; faux si rien à
    // annuler.
    Q_INVOKABLE bool cancel();
    // Crée la colonne satin des barreaux posés (mode « rungs »).
    Q_INVOKABLE bool finishRungs();

    // Surcouche : statique (points, poignées, reconstruite quand le document ou la sélection
    // change) puis dynamique (aperçu du geste, reconstruite à chaque mouvement).
    [[nodiscard]] const std::vector<HandleItem>& staticItems() const { return static_; }
    [[nodiscard]] const std::vector<HandleItem>& dynamicItems() const { return dynamic_; }
    [[nodiscard]] QString info() const { return info_; }
    [[nodiscard]] QVariantMap infoPoint() const {
        return {{QStringLiteral("x"), current_.x}, {QStringLiteral("y"), current_.y}};
    }

signals:
    void modeChanged();
    void messageChanged();
    void overlayChanged();

private:
    enum class Drag {
        None,
        Points,
        Rect,
        Fade,
        RailNode,
        RungEnd,
        GuideNode,
        Stroke,
        NewRung,
        BarEnd,
        BarMove,
        NewBar
    };
    struct Grip {
        enum class Type { RailNode, RungEnd, GuideNode, FillGuideNode, BarEnd, BarBody };
        Type type{Type::RailNode};
        int side{0}; // rail: 0=A, 1=B ; guide: indice de la courbe ; barreau directionnel: 0=A, 1=B
        int index{0}; // nœud ou barreau (barreau directionnel : son identifiant)
        PointMm pos;
    };
    [[nodiscard]] static PointMm toModel(double x, double y) { return screenToModel(x, y); }
    [[nodiscard]] static ScenePoint toScene(PointMm p) { return {p.x, -p.y}; }
    [[nodiscard]] std::uint64_t satinId() const { return satin_.objectId().toULongLong(); }
    [[nodiscard]] bool isGuideMode() const;
    // Guide ou rupture d'un remplissage (pas d'un satin automatique) : poignées des guides tracés.
    [[nodiscard]] bool isFillGuideMode() const;
    [[nodiscard]] std::vector<Grip> grips() const;
    [[nodiscard]] std::optional<Grip> gripAt(PointMm p) const;
    [[nodiscard]] int fadeHandleAt(PointMm p) const;
    [[nodiscard]] static PointMm fadeHandlePos(const QVariantMap& axis, int handle);
    // Position du fil `index` sur `count` : régulièrement réparti du début à la fin de l'axe.
    [[nodiscard]] static PointMm fadeStopPos(const QVariantMap& axis, int index, int count);
    [[nodiscard]] int fadeStopAt(PointMm p) const;
    [[nodiscard]] bool nearFadeLine(const QVariantMap& axis, PointMm p) const;
    bool insertRailNodeAt(PointMm p);
    // Maj+clic de l'outil satin : retire le barreau, ou le nœud de rail nu, sous le pointeur.
    bool removeSatinPartAt(PointMm p);
    void notePendingRungs();
    [[nodiscard]] PointMm onRail(int side, PointMm p) const;
    // Aperçu d'un barreau pendant le geste, avec sa direction et sa longueur.
    void showBarPreview(PointMm a, PointMm b, PointMm active);
    void rebuildStatic();
    void rebuildDynamic();
    void note(const QString& text, bool ok = true);
    void noteBarResult(bool ok);
    void finishDrag();

    StudioController& studio_;
    PointEditController& points_;
    FadeController& fade_;
    SatinController& satin_;
    QString mode_;
    std::uint64_t guidedTarget_{0};
    std::uint64_t barsProposedFor_{0}; // objet dont les barreaux automatiques ont été proposés
    void proposeBarsIfNeeded();
    bool pointsTurnedOn_{false};

    double scale_{1.0};
    Qt::KeyboardModifiers mods_{};
    Drag drag_{Drag::None};
    PointMm anchor_, current_;
    int rangeAnchor_{-1};
    int hitIndex_{-1};
    bool travelled_{false};
    bool additive_{false};
    int fadeHandle_{-1};
    std::optional<Grip> grip_;
    // Objet et révision du document à l'appui : un glisser de poignée périmé est abandonné.
    int hoverBar_{0};      // barreau directionnel sous le pointeur (son identifiant), 0 si aucun
    PointMm hoverPoint_{}; // dernier survol : ce que vise Suppr
    int hoverRung_{-1};    // barreau de colonne sous le pointeur
    int hoverGuide_{-1};   // guide (ou rupture) dont les nœuds sont montrés et saisissables
    std::uint64_t pressObject_{0};
    std::uint64_t pressRevision_{0};
    std::vector<PointMm> stroke_;
    std::vector<std::pair<PointMm, PointMm>> rungs_;
    QVariantMap fadePreview_;
    // Décalage centre − point saisi : déplacer le fondu par un fil ou la ligne, sans saut.
    PointMm fadeOffset_{};

    std::vector<HandleItem> static_;
    std::vector<HandleItem> dynamic_;
    QString message_;
    bool messageOk_{true};
    QString info_;
};

} // namespace openstitch::desktop_v2::studio
