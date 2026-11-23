#pragma once

// Types communs aux moteurs média (audio, vidéo). En-têtes seulement : aucune implémentation
// n'existe en phase 1. Les signatures sont provisoires et seront figées quand chaque moteur sera
// réellement écrit (audio : phase 3, vidéo et écrans : phase 4).

#include "core/Clock.h"
#include "core/Id.h"
#include "core/Result.h"

#include <QString>

#include <cstdint>
#include <functional>
#include <optional>
#include <utility>

namespace cueba {

// Position dans un média, en microsecondes depuis son début.
using MediaTime = std::chrono::microseconds;

// Identifiant d'instance de lecture : unique pour la durée de la session, jamais enregistré.
using InstanceId = std::uint64_t;

// Média désigné par un chemin absolu (le modèle de projet gère les chemins relatifs).
struct MediaSource {
    QString absolutePath;
};

// Ended : fin normale du média (dernière boucle terminée) ; Stopped : arrêt demandé.
enum class PlaybackState { Unloaded, Loading, Ready, Running, Paused, Fading, Stopping, Stopped, Ended, Error };

enum class StopMode {
    Immediate, // coupe immédiatement
    Fade,      // fondu de sortie de la durée donnée
};

// Boucle de lecture d'un média : 1 passage, n passages, ou infini (0).
struct PlaybackLoop {
    int count = 1;
    bool isInfinite() const { return count == 0; }
};

// Copie en lecture de l'état d'une instance, publiée par le moteur média. L'interface et le
// transport déporté n'affichent que cela : ils n'ont jamais leur propre copie de l'état.
struct PlaybackSnapshot {
    InstanceId id = 0;
    CueId cue;
    PlaybackState state = PlaybackState::Unloaded;
    // Position réellement jouée dans la passe en cours, à partir du début de la zone lue (étape
    // 6a) ; loopIndex : passe réellement jouée (0 = première), pas celle du décodeur, en avance.
    MediaTime position{0};
    std::optional<MediaTime> duration; // vide tant que le média n'a pas été réellement sondé
    double levelDb = 0.0;
    int loopIndex = 0;
    std::optional<Error> error;
};

struct PlaybackEvent {
    enum class Type { StateChanged, LoopRestarted, Ended, Error };
    Type type;
    PlaybackSnapshot snapshot;
};

// Abonnement : se désabonne à sa destruction. Déplaçable, non copiable.
class Subscription {
public:
    Subscription() = default;
    explicit Subscription(std::function<void()> unsubscribe) : m_unsubscribe(std::move(unsubscribe)) {}
    Subscription(Subscription&& other) noexcept : m_unsubscribe(std::exchange(other.m_unsubscribe, {})) {}
    Subscription& operator=(Subscription&& other) noexcept
    {
        if (this != &other) {
            reset();
            m_unsubscribe = std::exchange(other.m_unsubscribe, {});
        }
        return *this;
    }
    Subscription(const Subscription&) = delete;
    Subscription& operator=(const Subscription&) = delete;
    ~Subscription() { reset(); }

    void reset()
    {
        if (auto f = std::exchange(m_unsubscribe, {}))
            f();
    }
    bool active() const { return static_cast<bool>(m_unsubscribe); }

private:
    std::function<void()> m_unsubscribe;
};

} // namespace cueba
