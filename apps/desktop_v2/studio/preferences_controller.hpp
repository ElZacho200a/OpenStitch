// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <filesystem>
#include <map>
#include <string>

#include <QObject>
#include <QString>
#include <QVariantMap>

#include "preferences.hpp"

namespace openstitch::desktop_v2::studio {

// Adaptateur Qt des préférences d'interface (thème, densité, animations) et de la restauration de
// session (fichier courant, panneaux ouverts, zoom). Thème et densité passent par
// `core/preferences` (même fichier que le bureau V2) ; le reste vit dans un second fichier
// `clé=valeur` du même dossier. Aucune logique métier : le QML applique les valeurs.
//
// Langue : le moteur n'a qu'une langue (français) et aucune infrastructure de traduction ; aucun
// faux réglage n'est proposé (`languages` ne contient que « fr »).
// Raccourcis : fixes dans V1 comme dans V2 (table de défauts, pas de personnalisation) ; la
// feuille d'aide les liste telle qu'elle est définie.
class PreferencesController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString experienceMode READ experienceMode WRITE setExperienceMode NOTIFY
                   experienceModeChanged)
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY changed)
    Q_PROPERTY(QString effectiveTheme READ effectiveTheme NOTIFY changed)
    // Thème actif du moteur de thèmes (ThemeController) ; `theme` reste l'apparence demandée.
    Q_PROPERTY(QString themeId READ themeId WRITE setThemeId NOTIFY changed)
    Q_PROPERTY(QString density READ density WRITE setDensity NOTIFY changed)
    Q_PROPERTY(double densityScale READ densityScale NOTIFY changed)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY changed)
    Q_PROPERTY(QStringList languages READ languages CONSTANT)
    Q_PROPERTY(QVariantMap session READ session NOTIFY sessionChanged)
    Q_PROPERTY(QVariantMap panelLayout READ panelLayout NOTIFY panelLayoutChanged)
public:
    explicit PreferencesController(std::filesystem::path configDir, QObject* parent = nullptr);

    // Préférence d'interface indépendante du thème et du document.
    [[nodiscard]] QString experienceMode() const;
    // Faux tant que l'utilisateur n'a jamais choisi son mode : la question est posée au lancement.
    [[nodiscard]] bool experienceModeChosen() const { return experienceModeChosen_; }
    [[nodiscard]] QString theme() const;
    // « light » ou « dark » : « system » suit le schéma de couleurs de la plateforme.
    [[nodiscard]] QString effectiveTheme() const;
    [[nodiscard]] QString themeId() const;
    [[nodiscard]] QString density() const;
    [[nodiscard]] double densityScale() const;
    [[nodiscard]] bool reducedMotion() const { return reducedMotion_; }
    [[nodiscard]] QStringList languages() const { return {QStringLiteral("fr")}; }
    [[nodiscard]] QVariantMap session() const;
    // Disposition des panneaux dock (DockPanel.qml) : clé = identifiant stable du panneau
    // (objectName), valeur = {hidden, collapsed, detached: bool, x, y: double si déplacé}.
    // Distinct de `session` (restauration de document) : c'est une préférence d'interface
    // qui survit à un changement de fichier ou d'espace.
    [[nodiscard]] QVariantMap panelLayout() const;

    void setExperienceMode(const QString& id);
    void setTheme(const QString& id);
    void setThemeId(const QString& id);
    void setDensity(const QString& id);
    void setReducedMotion(bool on);

    // Mémorise l'état à restaurer : {file, workspace, editOpen, treeMode, zoom}. Valeurs
    // inconnues ignorées ; écrit aussitôt (une coupure ne perd rien).
    Q_INVOKABLE void rememberSession(const QVariantMap& state);
    Q_INVOKABLE void forgetSession();
    // Fusionne `state` dans l'état mémorisé de `panelId` (ne touche pas les autres champs ni
    // les autres panneaux) et écrit aussitôt.
    Q_INVOKABLE void setPanelState(const QString& panelId, const QVariantMap& state);
    Q_INVOKABLE void resetDefaults();
    [[nodiscard]] const std::filesystem::path& preferencesFile() const { return prefsFile_; }
    [[nodiscard]] const std::filesystem::path& sessionFile() const { return extraFile_; }

signals:
    void experienceModeChanged();
    void changed();
    void sessionChanged();
    void panelLayoutChanged();

private:
    void load();
    void save() const;

    std::filesystem::path prefsFile_;
    std::filesystem::path extraFile_;
    Preferences prefs_;
    bool reducedMotion_{false};
    QString experienceMode_{QStringLiteral("expert")};
    bool experienceModeChosen_{false};
    std::map<std::string, std::string> session_;
    // panelId -> (champ -> valeur texte) ; voir panelLayout()/setPanelState().
    std::map<std::string, std::map<std::string, std::string>> panelLayout_;
};

} // namespace openstitch::desktop_v2::studio
