#pragma once

// Fonctions communes aux outils de mesure audio-probe (miniaudio, RtAudio, PipeWire natif) :
// horloge, JSON, régression de dérive, analyse des fréquences par canal (critère P3).

#include <algorithm>
#include <atomic>
#include <sched.h>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace probe {

inline std::int64_t nowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

inline std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

inline std::string jsonEscape(const std::string& s)
{
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (static_cast<unsigned char>(c) < 0x20) { char buf[8]; std::snprintf(buf, sizeof buf, "\\u%04x", c); out += buf; }
        else out += c;
    }
    return out;
}

inline // Pente (trames / seconde) par moindres carrés, et écart-type des résidus (en trames).
std::pair<double, double> regression(const std::vector<std::pair<double, double>>& pts)
{
    if (pts.size() < 3)
        return {0, 0};
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (const auto& [x, y] : pts) {
        sx += x;
        sy += y;
        sxx += x * x;
        sxy += x * y;
    }
    const double n = static_cast<double>(pts.size());
    const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
    const double intercept = (sy - slope * sx) / n;
    double ss = 0;
    for (const auto& [x, y] : pts)
        ss += (y - (slope * x + intercept)) * (y - (slope * x + intercept));
    return {slope, std::sqrt(ss / n)};
}

inline // Amplitude d'une sinusoïde de fréquence f dans un canal (Goertzel).
double goertzelAmplitude(const std::vector<float>& s, int channels, int channel, size_t first, size_t count, double f,
                         int rate)
{
    const double w = 2.0 * M_PI * f / rate;
    const double coeff = 2.0 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (size_t i = 0; i < count; ++i) {
        const double x = s[(first + i) * static_cast<size_t>(channels) + static_cast<size_t>(channel)];
        const double s0 = x + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    const double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    return 2.0 * std::sqrt(std::max(power, 0.0)) / static_cast<double>(count);
}

// Fréquence propre à chaque canal pour le critère P3 : 500, 750, 1000… Hz.
inline std::vector<double> channelFrequencies(int channels)
{
    std::vector<double> f;
    for (int k = 0; k < channels; ++k)
        f.push_back(500.0 + 250.0 * k);
    return f;
}

struct ChannelResult {
    int dominant = -1;
    double levelDb = -240;
    double separationDb = 0;
    bool ok = false;
};

// Analyse d'un enregistrement entrelacé (P3) : pour chaque canal, la fréquence dominante, son
// niveau et l'écart avec la plus forte des autres. Seuils : bonne fréquence, ≥ 40 dB, > −40 dBFS.
inline std::vector<ChannelResult> analyzeChannels(const std::vector<float>& samples, int channels, size_t first,
                                                  size_t count, int rate)
{
    const std::vector<double> freqs = channelFrequencies(channels);
    std::vector<ChannelResult> out;
    for (int r = 0; r < channels; ++r) {
        std::vector<double> amp;
        for (double f : freqs)
            amp.push_back(goertzelAmplitude(samples, channels, r, first, count, f, rate));
        ChannelResult res;
        res.dominant = static_cast<int>(std::max_element(amp.begin(), amp.end()) - amp.begin());
        const double own = amp[static_cast<size_t>(r)];
        double other = 1e-12;
        for (int k = 0; k < channels; ++k)
            if (k != r)
                other = std::max(other, amp[static_cast<size_t>(k)]);
        res.separationDb = 20.0 * std::log10(std::max(own, 1e-12) / other);
        res.levelDb = 20.0 * std::log10(std::max(own, 1e-12));
        res.ok = res.dominant == r && res.separationDb >= 40.0 && res.levelDb > -40.0;
        out.push_back(res);
    }
    return out;
}

// Affiche le tableau P3 et renvoie vrai si tous les canaux sont bons.
inline bool printChannelResults(const std::vector<ChannelResult>& results)
{
    const std::vector<double> freqs = channelFrequencies(static_cast<int>(results.size()));
    std::printf("canal  attendu   reçu (fréquence dominante)  niveau      séparation  résultat\n");
    bool all = true;
    for (size_t r = 0; r < results.size(); ++r) {
        const ChannelResult& c = results[r];
        all = all && c.ok;
        std::printf("%5zu  %6.0f Hz  %6.0f Hz (canal %d)          %6.1f dBFS  %6.1f dB    %s\n", r, freqs[r],
                    freqs[static_cast<size_t>(c.dominant)], c.dominant, c.levelDb, c.separationDb, c.ok ? "OK" : "ÉCHEC");
    }
    std::printf("\nP3 (chaque fréquence sur son canal, séparation ≥ 40 dB, niveau > −40 dBFS) : %s\n",
                all ? "RÉUSSI" : "ÉCHEC");
    return all;
}

// Ordonnancement réel du thread appelant (à appeler de temps en temps depuis un rappel audio :
// rtkit peut accorder le temps réel un peu après le démarrage du thread). Sans allocation.
struct SchedSample {
    std::atomic<int> policy{-1}, priority{-1};
    void sample()
    {
        // sched_getscheduler / sched_getparam interrogent le noyau. pthread_getschedparam, lui,
        // renvoie une valeur mise en cache par la glibc, qui ignore un changement fait de
        // l'extérieur (rtkit) : constaté le 2026-11-22 (K21).
        sched_param p{};
        const int pol = sched_getscheduler(0);
        if (pol >= 0 && sched_getparam(0, &p) == 0) {
            priority.store(p.sched_priority, std::memory_order_relaxed);
            policy.store(pol, std::memory_order_relaxed);
        }
    }
    std::string text() const
    {
        const int raw = policy.load();
        if (raw < 0)
            return "inconnu (aucun rappel)";
#ifdef SCHED_RESET_ON_FORK
        const int pol = raw & ~SCHED_RESET_ON_FORK; // ajouté par rtkit
#else
        const int pol = raw;
#endif
        const char* name = pol == SCHED_FIFO ? "SCHED_FIFO (temps réel)"
                           : pol == SCHED_RR ? "SCHED_RR (temps réel)"
                           : pol == SCHED_OTHER ? "SCHED_OTHER (normal)"
                                                : "autre";
        return std::string(name) + ", priorité " + std::to_string(priority.load());
    }
};

} // namespace probe
