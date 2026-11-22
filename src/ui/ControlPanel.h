#pragma once

#include <QWidget>

class QAction;
class QLabel;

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

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void updateErrorText();
    QLabel* m_next = nullptr;
    QLabel* m_running = nullptr;
    QLabel* m_error = nullptr;
    QString m_errorText; // texte complet (l'étiquette en montre une ligne, l'infobulle tout)
};

} // namespace cueba::ui
