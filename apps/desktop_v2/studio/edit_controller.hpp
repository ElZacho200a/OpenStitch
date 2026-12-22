// SPDX-License-Identifier: Apache-2.0
#pragma once

// Adaptateur Qt Quick de la famille « sélection, transformations, calques, édition d'objets ».
// Aucune logique métier : les sélections lisent le projet vivant, toute mutation passe par
// `DocumentSession` (lots `project_ops` de core/ ou services à `ICommand`) en UNE étape
// d'annulation. Repère des paramètres : mm « scène » (celui du canevas, Y vers le bas) ; la
// conversion vers le repère modèle (Y vers le haut) est faite ici, une seule fois.

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "snap.hpp"
#include "studio_controller.hpp"

namespace openstitch::desktop_v2::studio {

class EditController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList tree READ tree NOTIFY treeChanged)
    Q_PROPERTY(QVariantList layers READ layers NOTIFY treeChanged)
    // Calque actif du document (reçoit les formes créées, pilote la source image) ; "" sans calque.
    Q_PROPERTY(QString activeLayer READ activeLayer NOTIFY treeChanged)
    Q_PROPERTY(QStringList savedSelections READ savedSelections NOTIFY savedSelectionsChanged)
    Q_PROPERTY(QStringList stitchTypes READ stitchTypes NOTIFY treeChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(bool snapEnabled READ snapEnabled WRITE setSnapEnabled NOTIFY snapChanged)
    Q_PROPERTY(bool eyedropper READ eyedropper WRITE setEyedropper NOTIFY eyedropperChanged)
    // Cibles d'édition sélectionnées : objets de broderie ET formes non brodées (espace Vecteur).
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionStateChanged)
    // Objets de BRODERIE seuls : les commandes propres aux points (ordre de couture, grouper,
    // aligner, pipette, calque) s'activent sur ce compte, pas sur `selectedCount`.
    Q_PROPERTY(
        int selectedEmbroideryCount READ selectedEmbroideryCount NOTIFY selectionStateChanged)
    // Vrai dans l'espace Vecteur (lié par Main.qml) : « tout sélectionner » et « inverser » visent
    // alors les FORMES, brodées ou non, quel que soit le chemin (raccourci, bouton, menu, palette).
    Q_PROPERTY(bool shapeScope READ shapeScope WRITE setShapeScope NOTIFY shapeScopeChanged)
    // Formes éditables désignées par la sélection (broderie ou non) : cible de `deleteShapes`.
    Q_PROPERTY(int selectedShapeCount READ selectedShapeCount NOTIFY selectionStateChanged)
    // Boîte de la sélection (mm scène) : x, y, width, height, cx, cy ; vide sans sélection.
    Q_PROPERTY(QVariantMap selectionBox READ selectionBox NOTIFY selectionStateChanged)
    // Identifiants (texte) des objets de broderie sélectionnés : {id: true}. Séparé de `tree`
    // pour qu'un clic ne reconstruise pas les milliers de lignes de l'arbre.
    Q_PROPERTY(QVariantMap selectedIdSet READ selectedIdSet NOTIFY selectionStateChanged)
public:
    explicit EditController(StudioController& studio, QObject* parent = nullptr);
    ~EditController() override;

    [[nodiscard]] QVariantList tree() const;
    [[nodiscard]] QVariantList layers() const;
    [[nodiscard]] QString activeLayer() const;
    [[nodiscard]] QStringList savedSelections() const;
    [[nodiscard]] QStringList stitchTypes() const;
    // Nom affiché d'un type rendu par `stitchTypes` (« auto_satin » → « Satin »).
    Q_INVOKABLE [[nodiscard]] QString stitchTypeName(const QString& type) const;
    [[nodiscard]] QString message() const { return message_; }
    [[nodiscard]] bool snapEnabled() const { return snap_; }
    void setSnapEnabled(bool value);
    [[nodiscard]] bool eyedropper() const { return eyedropper_; }
    void setEyedropper(bool value);
    [[nodiscard]] int selectedCount() const;
    [[nodiscard]] int selectedEmbroideryCount() const;
    [[nodiscard]] int selectedShapeCount() const;
    [[nodiscard]] bool shapeScope() const { return shapeScope_; }
    void setShapeScope(bool value);
    [[nodiscard]] QVariantMap selectionBox() const;
    [[nodiscard]] QVariantMap selectedIdSet() const;
    // Union des boîtes de la sélection, en mm scène ; vide sans sélection ni scène.
    [[nodiscard]] std::optional<stitch_render::RectMm> selectionBounds() const;

    // --- Sélection ---------------------------------------------------------------------------
    Q_INVOKABLE int selectAll();
    Q_INVOKABLE void selectNone();
    Q_INVOKABLE int invertSelection();
    Q_INVOKABLE int selectSameColor();
    Q_INVOKABLE int selectNeighbors();
    Q_INVOKABLE int selectByType(const QString& typeId);
    Q_INVOKABLE int selectByLayer(const QString& calqueId);
    Q_INVOKABLE int selectGroup(const QString& groupId);
    // Miettes (`stitch_analysis::small_object_ids`) : objets sélectionnables dont la forme est
    // sous `maxAreaMm2`. `selectSmallObjects` les sélectionne toutes ; `selectNextSmallObject`
    // n'en sélectionne qu'une, la suivante (ou précédente) après la sélection courante dans
    // l'ordre de couture, en boucle, pour les passer en revue une à une.
    Q_INVOKABLE [[nodiscard]] int smallObjectCount(double maxAreaMm2) const;
    Q_INVOKABLE int selectSmallObjects(double maxAreaMm2);
    Q_INVOKABLE bool selectNextSmallObject(double maxAreaMm2, bool forward = true);
    // Rectangle en mm scène. `crossing` : tout objet touché ; sinon seulement ceux entièrement
    // contenus. `additive` : s'ajoute à la sélection courante.
    Q_INVOKABLE int selectRect(double x0, double y0, double x1, double y1, bool crossing,
                               bool additive);
    // Espace Vecteur : mêmes gestes, mais par la FORME (son tracé), brodée ou non. Une forme
    // brodée est désignée par sa broderie (comme un clic), une forme non brodée par elle-même.
    Q_INVOKABLE int selectShapesRect(double x0, double y0, double x1, double y1, bool crossing,
                                     bool additive);
    Q_INVOKABLE int selectAllShapes();
    Q_INVOKABLE bool saveSelection(const QString& name);
    Q_INVOKABLE bool recallSelection(const QString& name);
    Q_INVOKABLE bool deleteSavedSelection(const QString& name);

    // --- Transformations (une étape d'annulation chacune) -------------------------------------
    Q_INVOKABLE bool rotate(double degrees); // anti-horaire, autour du centre de la sélection
    Q_INVOKABLE bool rotate90(bool clockwise);
    // Rotation autour d'un centre CHOISI (mm modèle, Y vers le haut, comme les champs de
    // placement), anti-horaire, entre -360 et 360 degrés : une étape d'annulation.
    Q_INVOKABLE bool rotateAround(double degrees, double pivotXmm, double pivotYmm);
    // Centre de la sélection dans le même repère (valeur par défaut du centre de rotation).
    Q_INVOKABLE [[nodiscard]] QVariantMap selectionCentreMm() const;
    Q_INVOKABLE bool mirror(bool horizontal);
    Q_INVOKABLE bool scale(double factor, double anchorXmm, double anchorYmm); // ancre en mm scène
    Q_INVOKABLE bool duplicate(double offsetMm = 5.0);
    // Presse-papiers : copier/couper/coller la sélection (objets de broderie et/ou formes).
    Q_INVOKABLE bool copySelection();
    Q_INVOKABLE bool cutSelection();
    Q_INVOKABLE bool pasteSelection();
    // Suppr de l'espace Points : supprime les objets sélectionnés. Une forme n'est conservée que si
    // une AUTRE de ses couches de points reste ; sinon elle part avec sa dernière couche (même
    // résultat que Suppr dans l'espace Vecteur). Une étape d'annulation.
    Q_INVOKABLE bool deleteSelection();
    // Retire seulement les POINTS des objets sélectionnés : la forme reste, reconvertible.
    Q_INVOKABLE bool removeStitchesOnly();
    // Supprime la FORME sélectionnée (convertie ou non) et les broderies qui en dépendent, en une
    // seule étape d'annulation. Suppr de l'espace Vecteur.
    Q_INVOKABLE bool deleteShapes();
    Q_INVOKABLE bool align(const QString& mode); // left centerH right top centerV bottom
    Q_INVOKABLE bool distribute(bool horizontal);
    // Placement numérique de la boîte (centre en mm modèle ; NaN = inchangé). Un seul objet :
    // `place` ; plusieurs : translation / échelle uniforme / rotation de l'ensemble.
    Q_INVOKABLE bool placeSelection(double xMm, double yMm, double widthMm, double heightMm,
                                    double rotateDeg);
    Q_INVOKABLE bool stack(const QString& move); // front back forward backward
    Q_INVOKABLE bool group(const QString& name = {});
    Q_INVOKABLE bool ungroup();
    Q_INVOKABLE bool renameObject(const QString& id, const QString& name);
    Q_INVOKABLE bool setObjectVisible(const QString& id, bool visible);
    Q_INVOKABLE bool setObjectLocked(const QString& id, bool locked);
    // Pipette : applique la couleur du fil de l'objet `sourceId` à la sélection.
    Q_INVOKABLE bool applyColorFrom(const QString& sourceId);

    // --- Déplacement à la souris (aperçu sans mutation, validation en UNE commande) ------------
    // `previewMove` rend le décalage corrigé (mm scène) et les repères (mm scène).
    Q_INVOKABLE bool beginMove();
    Q_INVOKABLE QVariantMap previewMove(double dxMm, double dyMm, double thresholdMm, bool snap);
    Q_INVOKABLE bool commitMove(double dxMm, double dyMm);
    Q_INVOKABLE void cancelMove();

    // --- Calques -----------------------------------------------------------------------------
    Q_INVOKABLE bool addLayer(const QString& name);
    Q_INVOKABLE bool renameLayer(const QString& id, const QString& name);
    Q_INVOKABLE bool removeLayer(const QString& id);
    Q_INVOKABLE bool duplicateLayer(const QString& id);
    Q_INVOKABLE bool setLayerVisible(const QString& id, bool visible);
    Q_INVOKABLE bool setLayerLocked(const QString& id, bool locked);
    Q_INVOKABLE bool moveLayer(const QString& id, int direction);
    Q_INVOKABLE bool moveSelectionToLayer(const QString& id);
    // Glisser-déposer de l'arbre : déplace toute la sélection si `objectId` en fait partie, sinon
    // cet objet seul (la sélection ne change pas pendant le geste : l'arbre n'est pas reconstruit).
    Q_INVOKABLE bool moveObjectToLayer(const QString& objectId, const QString& layerId);
    // Rend ce calque actif sans toucher à la sélection (même notion dans tous les canevas).
    Q_INVOKABLE bool setActiveLayer(const QString& id);
    // Isoler (Alt+clic sur l'oeil) : seul ce calque reste visible ; rappelé sur le calque déjà
    // isolé, réaffiche tout. Une étape d'annulation, aucun recalcul de segmentation.
    Q_INVOKABLE bool isolateLayer(const QString& id);
    Q_INVOKABLE bool showAllLayers();
    // Glisser-déposer d'un calque : `displayIndex` est le rang dans la liste affichée (0 = dessus).
    Q_INVOKABLE bool reorderLayer(const QString& id, int displayIndex);
    // Maj+clic dans l'arbre : sélectionne les objets entre `anchorId` et `id` (ordre affiché),
    // hors objets masqués ou dans un calque verrouillé.
    Q_INVOKABLE int selectTreeRange(const QString& anchorId, const QString& id, bool additive);
signals:
    void treeChanged();
    // La sélection (ou ce qu'elle désigne : boîte, compteurs) a changé ; aussi après
    // treeChanged.
    void selectionStateChanged();
    void messageChanged();
    void savedSelectionsChanged();
    void snapChanged();
    void eyedropperChanged();
    void shapeScopeChanged();

private:
    [[nodiscard]] QVariantList buildTree() const;
    mutable std::optional<QVariantList> treeCache_;
    [[nodiscard]] std::uint64_t treeStamp() const; // révision + scène, SANS la sélection
    std::uint64_t gateStamp_{0};                   // documentStamp() au dernier changed rediffusé
    std::uint64_t treeGateStamp_{0};               // treeStamp() au dernier treeChanged
    [[nodiscard]] std::vector<std::uint64_t> selectedIds() const;
    // Cibles des transformations géométriques (déplacer, pivoter, échelle, miroir, dupliquer) :
    // les broderies de `selectedIds` PLUS les formes non brodées sélectionnées (les opérations
    // `project_ops` correspondantes acceptent une forme vectorielle).
    [[nodiscard]] std::vector<std::uint64_t> selectedGeometryIds() const;
    [[nodiscard]] std::optional<ObjectId> selectedTextBlock() const;
    bool transformTextBlock(ObjectId owner, PointMm pivot, double degrees, double factor);
    bool removeTextBlock(ObjectId owner);
    // Remplace (ou complète) la sélection par des identifiants de broderie OU de forme.
    void selectMixedIds(const std::vector<std::uint64_t>& ids, bool additive = false);
    // Inversion par FORMES (espace Vecteur) : toute forme saisissable non désignée par la
    // sélection (ni elle-même, ni l'une de ses broderies).
    int invertShapes();
    [[nodiscard]] std::vector<std::uint64_t> smallObjects(double maxAreaMm2) const;
    [[nodiscard]] bool selectIds(const std::vector<std::uint64_t>& ids, bool additive = false);
    [[nodiscard]] bool visibleObject(std::uint64_t id) const;
    [[nodiscard]] bool selectableObject(std::uint64_t id) const;
    bool applyBatch(const std::string& batch, const QString& label, const QString& done);
    bool refuse(const QString& why);
    void say(const QString& text);
    [[nodiscard]] static std::string mergeBatches(const std::vector<std::string>& batches);
    [[nodiscard]] PointMm selectionCentreModel() const;

    StudioController& studio_;
    DocumentSession::Token token_{};
    QString message_;
    bool snap_{true};
    bool eyedropper_{false};
    bool shapeScope_{false};
    std::vector<std::pair<QString, std::vector<std::uint64_t>>> saved_;
    struct MoveState {
        SnapBox moving;
        std::vector<SnapBox> targets;
        std::vector<std::uint64_t> ids;
    };
    std::optional<MoveState> move_;
};

} // namespace openstitch::desktop_v2::studio
