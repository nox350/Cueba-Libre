#pragma once

#include "LevelMeter.h"
#include "core/Clock.h"

#include <QWidget>

#include <optional>
#include <utility>
#include <vector>

class QAction;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;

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
        QAction* resetPeaks; // réinitialiser les crêtes et les témoins d'écrêtage
        QAction* restartAtFailure = nullptr; // « Relancer à… » (6b) : bouton visible quand l'action est permise
        QAction* unlockSeekBar = nullptr;    // cadenas de la barre de saut (6b), cochable
        // 0.3.1 (décision de l'auteur) : « Pause cible » et « Tout en pause », qui basculent en « Reprendre ».
        QAction* pauseTarget = nullptr;
        QAction* pauseAll = nullptr;
    };
    ControlPanel(const Actions& actions, QWidget* parent = nullptr);

    void setNextCue(const QString& text);     // vide : aucune
    void setRunningCount(int count);
    void setLastError(const QString& message); // vide : aucune

    // Zone du transport (étape 6a). Deux sortes :
    //  - Target : la cible du transport (en lecture, ou terminée avec son issue) ;
    //  - Selection : aucune cue ne joue, la cue sélectionnée est montrée en atténué, sous le libellé
    //    « Sélection » ; les commandes de transport sont désactivées.
    // Vide : « Cible : aucune ».
    struct TargetView {
        enum class Kind { Target, Selection };
        Kind kind = Kind::Target;
        QString title;          // « 1 Wozzie »
        QString times;          // « 01:23.4 / −00:45.1 · passage 2/∞ »
        double fraction = -1.0; // négatif : inconnue
        bool paused = false;
        QString outcome;        // « arrêtée à 00:07.2 », « terminée », « échec à 00:07.2 » ; vide : en lecture
        // Étape 6b : déplacement dans la passe en cours (cible en lecture ou en pause, cue Audio
        // dont la durée réelle est connue) ; la barre montre alors la passe en cours.
        QString cueId;                     // identifiant de la cible (refus si elle change pendant un geste)
        std::optional<Duration> passLength; // vide : la barre ne fait qu'afficher
        double passFraction = -1.0;
    };
    void setTarget(const std::optional<TargetView>& view);
    // Cues en cours que l'on peut choisir comme cible : (identifiant, libellé).
    void setTargetChoices(const std::vector<std::pair<QString, QString>>& choices, const QString& current);

    // Vumètres généraux : une barre par canal de chaque sortie ouverte ; vumètre de la cible.
    struct OutputMeterView {
        QString name;
        std::vector<MeterReading> channels;
    };
    void setOutputMeters(const std::vector<OutputMeterView>& outputs);
    void setTargetMeter(const std::optional<MeterReading>& reading);
    // Mode Spectacle avec la préférence « Verrouiller la barre de saut » : la barre ne répond
    // qu'après un clic sur le cadenas, pour un seul saut. Le champ « Aller à » n'est pas concerné.
    void setSeekLock(bool active);
    QLineEdit* goToField() const { return m_goTo; }

signals:
    void targetChosen(const QString& cueId); // choix explicite de l'opérateur
    // Étape 6b. cueId : la cible au début du geste (clic sur la barre, saisie dans « Aller à »).
    void seekRequested(const QString& cueId, cueba::Duration position);
    void goToRequested(const QString& cueId, const QString& text);
    void seekCancelled(); // glissement annulé (Échap, ou la cible ne joue plus)
    void lockedSeekClick(); // clic sur la barre verrouillée (Mode Spectacle)

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

    void resizeEvent(QResizeEvent* event) override;

private:
    void updateErrorText();
    QLabel* m_next = nullptr;
    QLabel* m_running = nullptr;
    QLabel* m_error = nullptr;
    QLabel* m_targetCaption = nullptr; // « Cible : » ou « Sélection : »
    QLabel* m_targetTitle = nullptr;
    QLabel* m_targetTimes = nullptr;
    class SeekBar* m_targetBar = nullptr;
    QToolButton* m_unlockSeek = nullptr;
    QLineEdit* m_goTo = nullptr;
    QPushButton* m_goToButton = nullptr;
    QToolButton* m_restart = nullptr;
    bool m_seekLock = false;
    QString m_targetCue;  // cible affichée
    QString m_gestureCue; // cible au début du geste en cours
    void submitGoTo();
    void updateSeekLock();
    QComboBox* m_targetChoice = nullptr;
    LevelMeter* m_targetMeter = nullptr;
    QWidget* m_outputArea = nullptr;           // vumètres généraux (reconstruits si les sorties changent)
    QLabel* m_noOutput = nullptr;
    std::vector<std::vector<LevelMeter*>> m_outputMeters;
    QStringList m_outputNames;
    QAction* m_resetPeaks = nullptr;
    QString m_errorText; // texte complet (l'étiquette en montre une ligne, l'infobulle tout)
};

} // namespace cueba::ui
