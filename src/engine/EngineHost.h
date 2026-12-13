#pragma once

#include "engine/CueEngine.h"

#include <QObject>
#include <QThread>

#include <memory>
#include <optional>
#include <unordered_map>

namespace cueba {

// État du moteur publié vers le thread propriétaire : copie en lecture, jamais modifiable.
struct EngineStatus {
    CueId playhead;
    std::unordered_map<CueId, CueRunState> active;
    std::unordered_map<CueId, MediaPoint> failures; // positions d'échec (« Relancer à… », 6b)
    friend bool operator==(const EngineStatus&, const EngineStatus&) = default;
};

// Ponctualité des réveils du moteur sur l'horloge réelle (critère D5, K35, K36) : retard de
// chaque réveil du minuteur sur l'échéance demandée par le moteur. Bilan écrit dans le journal
// à la destruction de l'hôte, pour les essais sur vraies machines.
struct EngineWakeupStats {
    static constexpr Duration lateThreshold = std::chrono::milliseconds(5); // critère D5
    int count = 0;
    int late = 0; // retard ≥ lateThreshold
    Duration total{0};
    Duration worst{0};
    void add(Duration lateness);

    // Détail au journal de chaque réveil en retard, avec son heure (K36 : savoir ce qui l'a
    // causé), au plus une ligne par seconde pour ne pas inonder le journal si le système retarde
    // tout. Vrai s'il faut écrire une ligne pour le retard constaté à « now » ; « undetailed »
    // reçoit alors le nombre de retards tus depuis la ligne précédente.
    static constexpr Duration detailInterval = std::chrono::seconds(1);
    std::optional<ClockTime> lastDetail;
    int notDetailed = 0;
    bool shouldDetail(ClockTime now, int& undetailed);
};

// Héberge un CueEngine dans son propre thread, cadencé par l'horloge réelle (SteadyClock). Toutes
// les méthodes publiques s'appellent depuis le thread propriétaire (l'interface) ; elles déposent
// l'opération dans la file du thread moteur et rendent la main aussitôt. Les événements et l'état
// reviennent par signaux, dans le thread propriétaire.
// Le thread moteur n'a pas de boucle d'événements Qt : il attend sa file ou sa prochaine échéance
// directement auprès du système (variable de condition). K36 : sous Windows, la livraison d'un
// minuteur Qt par la file de messages du thread pouvait attendre le minuteur de secours de Qt
// (10 à 16 ms), d'où des réveils en retard de 5 à 27 ms mesurés sur un vrai PC.
class EngineHost : public QObject {
    Q_OBJECT
public:
    explicit EngineHost(std::shared_ptr<const ExecutorRegistry> executors, QObject* parent = nullptr);
    // clock : horloge partagée avec les moteurs média (mêmes instants) ; nulle : SteadyClock propre.
    EngineHost(std::shared_ptr<const ExecutorRegistry> executors, std::shared_ptr<const IClock> clock,
               QObject* parent = nullptr);
    // Arrête toutes les cues, puis le thread moteur.
    ~EngineHost() override;

    void setProject(std::shared_ptr<const Project> project);
    void setPlayhead(CueId cue);
    void go();
    void start(CueId cue);
    void stop(CueId cue);
    void stopAll();
    void panic(Duration fade = Duration(0)); // voir CueEngine::panic
    void pause(CueId cue);
    void resume(CueId cue);
    void pauseAll();
    void resumeAll();
    void restart(CueId cue);
    // Étape 6b (voir CueEngine) ; un refus arrive par operationFailed.
    void seek(CueId cue, Duration position);
    void startAt(CueId cue, MediaPoint at);
    void restartAtFailure(CueId cue, Duration before);

    // Dernier état reçu du thread moteur.
    const EngineStatus& status() const { return m_status; }
    CueRunState state(CueId cue) const;
    bool hasActiveCues() const { return !m_status.active.empty(); }

    // Attend que toutes les opérations déjà déposées aient été traitées et que leurs événements
    // soient livrés (tests et fermeture). Ne pas appeler depuis un gestionnaire d'événement.
    void sync();

    // Bilan des réveils jusqu'ici (attend le thread moteur, comme sync()).
    EngineWakeupStats wakeupStats() const;

    class Worker;

signals:
    void eventOccurred(const cueba::EngineEvent& event);
    void statusChanged();
    void operationFailed(const QString& message);
    // Après un GO réussi : nouvelle position de la tête de lecture (nulle en fin de liste).
    void playheadAdvanced(cueba::CueId playhead);

private:
    void post(std::function<void(CueEngine&)> operation);
    void postChecked(std::function<Result<void>(CueEngine&)> operation); // refus → operationFailed

    std::unique_ptr<Worker> m_worker; // file et état du thread moteur
    std::unique_ptr<QThread> m_thread;
    EngineStatus m_status;
};

} // namespace cueba
