#pragma once

#include "ShortcutCatalog.h"
#include "core/Result.h"
#include "media_api/IAudioEngine.h"
#include "settings/Preferences.h"

#include <QDialog>

#include <functional>
#include <map>
#include <optional>

class QCheckBox;
class QComboBox;
class QKeySequenceEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTableWidget;

namespace cueba::ui {

// Changement du mot de passe du Mode Spectacle demandé dans la boîte (nouveau vide : retrait).
struct PasswordChange {
    QString current;
    QString newPassword;
};

// Sortie du projet ouvert réglée dans l'onglet Audio (provisoire, jusqu'à la fenêtre
// Périphériques de la 6c.3) : la première sortie logique du projet.
struct AudioPatchChoice {
    QString projectId;
    QString projectName;
    QString outputId;
    QString outputName;
    QString currentDevice; // vide : non reliée
    bool fromLegacy = false; // reliée par l'ancien réglage (projet migré, pas encore enregistré)
};

// Boîte Préférences : Général, Raccourcis, Mode Spectacle. Elle ne modifie rien elle-même :
// elle édite une copie, et OK passe la demande à « apply » (MainWindow::applyPreferences), qui
// vérifie tout et applique tout ou rien. En cas de refus, la boîte reste ouverte avec le message.
class PreferencesDialog : public QDialog {
    Q_OBJECT
public:
    enum class Page { General, Shortcuts, ShowMode, Audio };
    using Apply = std::function<Result<void>(const Preferences&, const std::optional<PasswordChange>&)>;

    // audioDevices : sorties réellement présentes (moteur audio) ; vide (nullopt) : moteur audio
    // indisponible, l'onglet Audio le dit.
    PreferencesDialog(const Preferences& prefs, const ShortcutMap& shortcuts, Apply apply, QWidget* parent = nullptr,
                      std::optional<std::vector<AudioDeviceInfo>> audioDevices = std::nullopt,
                      std::optional<AudioPatchChoice> audioChoice = std::nullopt);

    void setPage(Page page);
    Preferences preferences() const; // copie modifiée (raccourcis : écarts aux valeurs par défaut)
    const ShortcutMap& shortcuts() const { return m_shortcuts; }
    std::optional<PasswordChange> passwordChange() const;
    // Problèmes qui empêchent de valider (raccourcis, confirmation du mot de passe).
    QStringList problems() const;
    QPushButton* okButton() const { return m_ok; }

    // Modification d'une ligne de raccourci, comme le ferait la saisie (utilisée aussi par les tests).
    void setShortcut(const QString& id, const QList<QKeySequence>& sequences);
    void resetShortcut(const QString& id);
    void resetAllShortcuts();

    void accept() override;

private:
    void buildGeneral(QTabWidget* tabs);
    void buildShortcuts(QTabWidget* tabs);
    void buildShowMode(QTabWidget* tabs);
    void buildAudio(QTabWidget* tabs, const std::optional<std::vector<AudioDeviceInfo>>& devices);
    void refreshRow(const QString& id);
    void refreshProblems();

    Preferences m_original;
    std::optional<AudioPatchChoice> m_audioChoice;
    ShortcutMap m_shortcuts;
    Apply m_apply;
    QTabWidget* m_tabs = nullptr;
    QCheckBox* m_confirmDelete = nullptr;
    QSpinBox* m_increment = nullptr;
    QTableWidget* m_table = nullptr;
    std::map<QString, int> m_rows;
    QLabel* m_problems = nullptr;
    QLineEdit* m_current = nullptr;
    QLineEdit* m_new = nullptr;
    QLineEdit* m_confirm = nullptr;
    QCheckBox* m_remove = nullptr;
    QPushButton* m_ok = nullptr;
    QComboBox* m_audioOutput = nullptr;
    bool m_refreshing = false;
};

} // namespace cueba::ui
