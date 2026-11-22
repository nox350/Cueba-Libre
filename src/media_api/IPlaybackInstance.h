#pragma once

#include "media_api/MediaTypes.h"

#include <vector>

namespace cueba {

// Instance de lecture d'un média (audio ou vidéo), créée par un moteur média pour une cue.
// Le moteur de cues et le panneau de transport agissent sur cette instance réelle, jamais sur
// une copie. Les méthodes sont appelées depuis le thread du moteur de cues.
class IPlaybackInstance {
public:
    virtual ~IPlaybackInstance() = default;
    virtual InstanceId id() const = 0;
    virtual Result<void> load() = 0;              // préchargement : décodeur ouvert, tampons remplis
    virtual Result<void> start(ClockTime at) = 0; // démarrage à un instant d'horloge donné
    virtual void pause() = 0;
    virtual void resume() = 0;
    virtual void stop(StopMode mode, Duration fade = Duration(0)) = 0;
    virtual Result<void> seek(MediaTime position) = 0;
    virtual void setLevel(double db, Duration ramp = Duration(0)) = 0;
    virtual void setLoop(PlaybackLoop loop) = 0;
    virtual PlaybackSnapshot snapshot() const = 0; // sans verrou bloquant
};

// Registre des instances réelles, partagé par le moteur de cues et le transport déporté.
class IPlaybackRegistry {
public:
    virtual ~IPlaybackRegistry() = default;
    virtual std::vector<PlaybackSnapshot> active() const = 0;
    virtual IPlaybackInstance* find(InstanceId id) = 0;
    // Événements livrés sur le thread du moteur de cues.
    virtual Subscription subscribe(std::function<void(const PlaybackEvent&)> handler) = 0;
};

} // namespace cueba
