#pragma once

#include <QWidget>

#include <optional>
#include <utility>
#include <vector>

class QAction;
class QComboBox;
class QLabel;
class QProgressBar;

namespace cueba::ui {

// Commandes générales : gros boutons GO, STOP, Tout arrêter, PANIC, Précédente, Suivante, et
// état d'un coup d'œil (prochaine cue, cues en cours, dernière erreur). Chaque bouton porte
// une action de la fenêtre : il ne peut exister sans action réelle, et il suit son état.
class ControlPanel : public QWidget {
    Q_OBJECT
public:
    struct Actions {
        QAction* go;
        QAction* stop;
        QAction* stopAll;
        QAction* panic;
        QAction* previous;
        QAction* next;
    };
    ControlPanel(const Actions& actions, QWidget* parent = nullptr);

    void setNextCue(const QString& text);     // vide : aucune
    void setRunningCount(int count);
    void setLastError(const QString& message); // vide : aucune

    // Cible du transport (étape 6a) : numéro et nom en grand, temps, progression. Vide : aucune.
    struct TargetView {
        QString title;          // « 1 · Wozzie »
        QString times;          // « 01:23.4 / −00:45.1 · passage 2/∞ »
        double fraction = -1.0; // négatif : inconnue
        bool paused = false;
        bool ended = false;     // la cible ne joue plus (elle reste affichée, jamais remplacée en silence)
    };
    void setTarget(const std::optional<TargetView>& view);
    // Cues en cours que l'on peut choisir comme cible : (identifiant, libellé).
    void setTargetChoices(const std::vector<std::pair<QString, QString>>& choices, const QString& current);

signals:
    void targetChosen(const QString& cueId); // choix explicite de l'opérateur

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void updateErrorText();
    QLabel* m_next = nullptr;
    QLabel* m_running = nullptr;
    QLabel* m_error = nullptr;
    QLabel* m_targetTitle = nullptr;
    QLabel* m_targetTimes = nullptr;
    QProgressBar* m_targetBar = nullptr;
    QComboBox* m_targetChoice = nullptr;
    QString m_errorText; // texte complet (l'étiquette en montre une ligne, l'infobulle tout)
};

} // namespace cueba::ui
