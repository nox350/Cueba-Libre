#pragma once

// Backend audio Windows et macOS : miniaudio 0.11.26 (domaine public / MIT-0), WASAPI sous
// Windows, CoreAudio sous macOS. Décision du 2026-12-11 (étape de portabilité, point 2). Linux
// garde PipeWire natif (miniaudio y avait échoué sur P5 avec son backend PulseAudio).
//
// Même contrat que PipeWireBackend :
//  - sorties réellement présentes, identifiées par l'identifiant stable du système (identifiant
//    d'extrémité WASAPI, UID CoreAudio) ;
//  - un flux ne bascule jamais vers une autre sortie si la sienne disparaît : il passe en « Lost » ;
//  - rappel temps réel sans allocation ni verrou (seulement des atomiques) ;
//  - apparitions et disparitions de sorties relevées par comparaison des listes (miniaudio ne les
//    annonce pas), au plus toutes les 500 ms.

#include "IAudioBackend.h"

#include <memory>

namespace cueba::audio {

class MiniaudioBackend final : public IAudioBackend {
public:
    // Échec : aucun backend audio du système n'a pu être initialisé.
    static Result<std::unique_ptr<MiniaudioBackend>> create();
    ~MiniaudioBackend() override;

    QString name() const override;
    std::vector<AudioDeviceInfo> devices() override;
    Result<int> openOutput(const OutputConfig& config, IRenderer* renderer) override;
    void closeOutput(int handle) override;
    StreamStatus status(int handle) override;
    std::vector<DeviceEvent> takeDeviceEvents() override;
    std::optional<std::chrono::microseconds> outputLatency(int handle) override;

private:
    MiniaudioBackend();
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace cueba::audio
