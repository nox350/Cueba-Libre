#pragma once

// Backend audio Linux : API native de PipeWire (libpipewire 0.3, MIT). Décision du 2026-11-22
// (ARCHITECTURE §2.1), d'après le prototype audio-probe-pipewire.

#include "IAudioBackend.h"

#include <memory>

namespace cueba::audio {

class PipeWireBackend final : public IAudioBackend {
public:
    // Échec : PipeWire absent ou injoignable (un Linux sans PipeWire n'est pas pris en charge, K22).
    static Result<std::unique_ptr<PipeWireBackend>> create();
    ~PipeWireBackend() override;

    QString name() const override { return QStringLiteral("pipewire"); }
    std::vector<AudioDeviceInfo> devices() override;
    Result<int> openOutput(const OutputConfig& config, IRenderer* renderer) override;
    void closeOutput(int handle) override;
    StreamStatus status(int handle) override;
    std::vector<DeviceEvent> takeDeviceEvents() override;

private:
    PipeWireBackend();
    struct Impl;
    std::unique_ptr<Impl> d;
};

// Demande la priorité temps réel pour un thread à rtkit (D-Bus système), comme le fait le
// serveur PipeWire pour ses propres threads (K21 : le module-rt de PipeWire 1.0.5 ne la rend pas
// effective pour un client). Fixe d'abord RLIMIT_RTTIME à la limite exigée par rtkit.
Result<void> requestRealtime(long threadId);
// Ordonnancement réel d'un thread, lu dans le noyau (« SCHED_RR 20 », « SCHED_OTHER »).
QString schedulingOf(long threadId);

} // namespace cueba::audio
