#pragma once

// Interface interne de cueba_audio entre le moteur et la bibliothèque système (PipeWire natif sous
// Linux ; miniaudio ou RtAudio pour Windows et macOS, à décider en phase 9). Changer de bibliothèque
// ne touche que l'implémentation de cette interface.

#include "core/Result.h"
#include "media_api/IAudioEngine.h"

#include <QString>

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

namespace cueba::audio {

// Rendu temps réel d'un périphérique (le mixeur). Appelé par le thread de données du backend.
class IRenderer {
public:
    virtual ~IRenderer() = default;
    virtual void render(float* out, std::uint32_t frames) noexcept = 0;
    // Période réelle du système, quand il appelle le rendu par rafales : WASAPI partagé travaille
    // par blocs d'environ 10 ms que miniaudio découpe en appels de 256 trames. Appelé avant le
    // premier rendu d'un flux ; sans cet appel, la période est celle des appels eux-mêmes.
    virtual void setSystemPeriod(std::chrono::microseconds) noexcept {}
};

struct OutputConfig {
    QString deviceId;   // AudioDeviceInfo::persistentId
    int channels = 2;
    int sampleRate = 48000;
    int periodFrames = 256;
};

enum class StreamState { Starting, Running, Lost, Error };

struct StreamStatus {
    StreamState state = StreamState::Starting;
    QString error;          // message en français si Lost ou Error (nom lisible de la sortie)
    QString detail;         // détail technique du système (anglais possible) : pour le journal seulement
    std::int64_t changedNs = 0; // instant (horloge monotone) du dernier changement d'état
    long dataThread = 0;    // identifiant noyau du thread temps réel (0 : pas encore de rappel)
    QString scheduling;     // ordonnancement réel de ce thread (« SCHED_RR 20 »…)
};

struct DeviceEvent {
    enum class Type { Added, Removed };
    Type type{};
    QString deviceId;
    std::int64_t atNs = 0;
};

class IAudioBackend {
public:
    virtual ~IAudioBackend() = default;
    virtual QString name() const = 0;
    // Sorties réellement présentes (jamais une liste codée en dur).
    virtual std::vector<AudioDeviceInfo> devices() = 0;
    // Ouvre un flux vers une sortie ; le renderer est appelé dans le thread temps réel.
    virtual Result<int> openOutput(const OutputConfig& config, IRenderer* renderer) = 0;
    virtual void closeOutput(int handle) = 0;
    virtual StreamStatus status(int handle) = 0;
    // Apparitions et disparitions de sorties depuis le dernier appel.
    virtual std::vector<DeviceEvent> takeDeviceEvents() = 0;
    // Retard annoncé par le système entre le début d'un rendu et l'instant où sa première trame
    // sort de la carte (tampons du système, de la carte, convertisseurs) ; vide si le système ne
    // le dit pas. Valeur du système, pas une mesure : la synchronisation entre cartes l'utilise,
    // corrigée au besoin par l'utilisateur (Préférences › Audio).
    virtual std::optional<std::chrono::microseconds> outputLatency(int handle)
    {
        (void)handle;
        return std::nullopt;
    }
};

} // namespace cueba::audio
