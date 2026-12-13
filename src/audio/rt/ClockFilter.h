#pragma once

// Horloge filtrée d'une sortie (synchronisation entre cartes) : à partir des couples (trame,
// instant) relevés au début de chaque rendu, estime l'instant de n'importe quelle trame et la
// vitesse réelle de la carte par rapport à l'horloge du système. Boucle à verrouillage de délai
// du second ordre, comme celle de JACK : l'instant d'un rendu isolé varie de quelques dixièmes de
// milliseconde (ordonnancement, appels par rafales sous WASAPI), l'estimation filtrée beaucoup
// moins. Sans allocation ni verrou : appelée dans le thread temps réel.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace cueba::audio {

class ClockFilter {
public:
    explicit ClockFilter(int nominalRate = 48000) : m_nominalUsPerFrame(1e6 / nominalRate) { reset(); }

    void reset()
    {
        m_valid = false;
        m_updates = 0;
        m_usPerFrame = m_nominalUsPerFrame;
        m_elapsedUs = 0.0;
    }

    // Couple relevé au début d'un rendu : « frame » est la première trame du rendu.
    void update(std::uint64_t frame, std::int64_t timeUs)
    {
        if (!m_valid) {
            m_frame = frame;
            m_timeUs = double(timeUs);
            m_valid = true;
            m_updates = 1;
            return;
        }
        if (frame <= m_frame)
            return;
        const double frames = double(frame - m_frame);
        const double predicted = m_timeUs + frames * m_usPerFrame;
        const double error = double(timeUs) - predicted;
        // Saut (flux suspendu, réveil après une veille, horloge du système recalée) : on repart de
        // la nouvelle mesure, en gardant la vitesse apprise.
        if (std::fabs(error) > kResyncUs) {
            m_frame = frame;
            m_timeUs = double(timeUs);
            ++m_resyncs;
            return;
        }
        const double dtUs = frames * m_usPerFrame;
        m_elapsedUs += dtUs;
        // Bande passante : large au début pour converger vite, puis étroite pour une vitesse précise
        // (de 1 Hz à 0,05 Hz en une trentaine de secondes).
        const double bandwidthHz = std::max(kMinBandwidthHz, kMaxBandwidthHz / (1.0 + m_elapsedUs / 3e6));
        const double omega = 2.0 * kPi * bandwidthHz * dtUs / 1e6;
        const double a = std::min(std::sqrt(2.0) * omega, 1.0);
        const double b = omega * omega;
        m_frame = frame;
        m_timeUs = predicted + a * error;
        m_usPerFrame += b * error / frames;
        // Garde-fou : une vraie carte ne s'écarte jamais de 1 % de sa fréquence nominale.
        m_usPerFrame = std::clamp(m_usPerFrame, m_nominalUsPerFrame * 0.99, m_nominalUsPerFrame * 1.01);
        ++m_updates;
    }

    bool valid() const { return m_valid; }
    // Estimation fiable : quelques secondes de mesures.
    bool settled() const { return m_valid && m_elapsedUs >= kSettleUs; }
    // Instant estimé (µs, horloge du système) où la trame « frame » est rendue.
    double timeOfFrame(std::uint64_t frame) const
    {
        return m_timeUs + (double(frame) - double(m_frame)) * m_usPerFrame;
    }
    // Trame rendue à l'instant « timeUs » (peut être fractionnaire).
    double frameAt(double timeUs) const { return double(m_frame) + (timeUs - m_timeUs) / m_usPerFrame; }
    // Vitesse réelle / vitesse nominale (1,00001 : la carte va 10 ppm trop vite).
    double ratio() const { return m_nominalUsPerFrame / m_usPerFrame; }
    std::uint64_t resyncs() const { return m_resyncs; }

    // État copiable, publié par le temps réel pour les autres threads (OutputDevice).
    struct State {
        bool valid = false, settled = false;
        std::uint64_t frame = 0;
        double timeUs = 0.0, usPerFrame = 0.0, nominalUsPerFrame = 0.0;
        double timeOfFrame(std::uint64_t f) const { return timeUs + (double(f) - double(frame)) * usPerFrame; }
        double frameAt(double t) const { return double(frame) + (t - timeUs) / usPerFrame; }
        double ratio() const { return nominalUsPerFrame / usPerFrame; }
    };
    State state() const { return {m_valid, settled(), m_frame, m_timeUs, m_usPerFrame, m_nominalUsPerFrame}; }

    static constexpr double kPi = 3.14159265358979323846;
    static constexpr double kResyncUs = 50000.0;
    static constexpr double kMaxBandwidthHz = 1.0;
    static constexpr double kMinBandwidthHz = 0.05;
    static constexpr double kSettleUs = 10e6; // une carte qui vient d'être réveillée met quelques secondes à se stabiliser

private:
    double m_nominalUsPerFrame;
    bool m_valid = false;
    std::uint64_t m_updates = 0;
    std::uint64_t m_resyncs = 0;
    std::uint64_t m_frame = 0;
    double m_timeUs = 0.0;
    double m_usPerFrame = 0.0;
    double m_elapsedUs = 0.0;
};

} // namespace cueba::audio
