#pragma once

#include "commands/CommandDispatcher.h"
#include "commands/CueCommands.h"
#include "media_api/IMediaProbe.h"

#include <QGroupBox>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <map>
#include <memory>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QStackedWidget;
class QVBoxLayout;

namespace cueba::ui {

// Section de l'inspecteur propre à un type de cue. Elle affiche les paramètres de la cue et
// transmet chaque modification sous forme de commande (jamais de modification directe).
class InspectorSection : public QGroupBox {
    Q_OBJECT
public:
    using Submit = std::function<void(edit::CommandResult)>;
    InspectorSection(const QString& title, Submit submit, QWidget* parent);
    virtual void load(const Project& project, const Cue& cue) = 0;
    // État réel du fichier de la cue (bibliothèque multimédia) ; vide : inconnu ou aucun fichier.
    virtual void setMediaInfo(const std::optional<MediaFileInfo>& /*info*/) {}

signals:
    // Choisir ou relier le fichier de la cue : la fenêtre ouvre la boîte et vérifie le contenu.
    void mediaFileRequested(CueId cue);

protected:
    Submit m_submit;
    bool m_loading = false; // pas de commande pendant le remplissage des champs
};

// Registre des sections par type de cue : un nouveau type ajoute sa section sans modifier
// l'inspecteur. Un type sans section n'affiche que les propriétés communes.
class InspectorSectionRegistry {
public:
    using Factory = std::function<InspectorSection*(InspectorSection::Submit, QWidget* parent)>;
    void add(const CueTypeId& type, Factory factory) { m_factories[type] = std::move(factory); }
    InspectorSection* create(const CueTypeId& type, InspectorSection::Submit submit, QWidget* parent) const;

private:
    std::map<CueTypeId, Factory> m_factories;
};
void registerBuiltinSections(InspectorSectionRegistry& registry);

// Inspecteur : propriétés de la cue courante, en sections (Général, Minutage, Enchaînement,
// Notes, section du type). Chaque champ passe par les fabriques edit::* et le dispatcher : une
// étape d'annulation, refusée en Mode Spectacle (l'inspecteur y est en lecture seule).
class Inspector : public QWidget {
    Q_OBJECT
public:
    Inspector(CommandDispatcher& dispatcher, std::shared_ptr<const InspectorSectionRegistry> sections,
              QWidget* parent = nullptr);

    // Cues sélectionnées et cue courante ; à rappeler après chaque modification du projet.
    void showCues(const std::vector<CueId>& selection, CueId current);
    void setReadOnly(bool readOnly);
    // K44 (décision de l'auteur, 2026-12-13) : la cue affichée joue ; ses changements ne
    // s'appliqueront qu'à son prochain départ, et l'inspecteur le dit.
    void setPlaying(bool playing);
    void flush(); // valide toute saisie en attente (champ ayant le focus, notes) pour la cue affichée
    CueId cue() const { return m_cue; }

    // État des fichiers (fichier introuvable, illisible…), fourni par la fenêtre.
    void setMediaInfoProvider(std::function<std::optional<MediaFileInfo>(const QString&)> provider)
    {
        m_mediaInfo = std::move(provider);
    }

signals:
    void editFailed(const QString& message);
    void mediaFileRequested(CueId cue);

private:
    void submit(edit::CommandResult command);
    void refresh();
    void commitText(QLineEdit* field, const std::function<edit::CommandResult(const Project&, const QString&)>& make);

    std::function<std::optional<MediaFileInfo>(const QString&)> m_mediaInfo;
    CommandDispatcher& m_dispatcher;
    std::shared_ptr<const InspectorSectionRegistry> m_sections;
    CueId m_cue;
    CueTypeId m_sectionType;
    bool m_loading = false;
    bool m_readOnly = false;
    bool m_multiple = false;

    QStackedWidget* m_pages = nullptr;
    QLabel* m_message = nullptr;
    QWidget* m_content = nullptr;
    QLabel* m_type = nullptr;
    QLabel* m_issues = nullptr;
    QLabel* m_playingNotice = nullptr;
    QLineEdit* m_number = nullptr;
    QLineEdit* m_name = nullptr;
    QComboBox* m_color = nullptr;
    QCheckBox* m_enabled = nullptr;
    QLineEdit* m_preWait = nullptr;
    QLineEdit* m_postWait = nullptr;
    QComboBox* m_continue = nullptr;
    QComboBox* m_startMode = nullptr; // 0.3.1 : réglage de l'enchaînement de la précédente, vu d'ici
    CueId m_startFrom;                // cue dont « Départ de cette cue » règle l'enchaînement
    QLabel* m_continueRule = nullptr;
    QLineEdit* m_description = nullptr;
    QPlainTextEdit* m_notes = nullptr;
    QTimer m_notesTimer;
    QVBoxLayout* m_sectionHost = nullptr;
    InspectorSection* m_section = nullptr;
};

} // namespace cueba::ui
