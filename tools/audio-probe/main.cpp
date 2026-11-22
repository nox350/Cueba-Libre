// audio-probe : prototype de mesure de la bibliothèque audio (phase 3, étape 1).
//
// Mesure, sur le vrai matériel, les critères P1 à P6 de la ROADMAP :
//   P1  list          énumération réelle des périphériques, par backend ;
//   P2  play          plusieurs périphériques ouverts en même temps, cadence, xruns ;
//   P3  multichannel  8 canaux, une fréquence par canal, analyse de l'enregistrement ;
//   P4  play --voices N : charge du callback ;
//   P5  play          débranchement / rebranchement pendant la lecture ;
//   P6  play          dérive de chaque carte par rapport à l'horloge du système (ppm).
//
// Ce n'est pas l'application : pas de Qt, pas de règle d'interface. Mais les règles du temps
// réel sont déjà appliquées dans les callbacks (aucune allocation, aucun verrou, aucune E/S) :
// ils ne font qu'écrire des atomiques et des tampons préalloués. Tout le reste se fait sur le
// thread principal.

#include "ma_config.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;
std::atomic<bool> g_stop{false};
void onSignal(int) { g_stop = true; }

std::int64_t nowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();
}

// ---------------------------------------------------------------------------------------------
// Options de la ligne de commande

struct Options {
    std::string command;
    std::string backend = "pulse";
    std::vector<std::string> devices; // --device (plusieurs possibles)
    std::string playDevice, recordDevice;
    int channels = 2;
    int rate = 48000;
    int period = 256;
    double seconds = 60;
    int voices = 1;
    std::string report;
};

void usage()
{
    std::fprintf(stderr,
                 "Utilisation :\n"
                 "  audio-probe list [--backend alsa|pulse|jack|all] [--report FICHIER.json]\n"
                 "  audio-probe play --backend B --device SEL [--device SEL...] [--channels 2]\n"
                 "                   [--rate 48000] [--period 256] [--seconds 1800] [--voices 1]\n"
                 "                   [--report FICHIER.json]\n"
                 "  audio-probe multichannel --backend B --play SEL --record SEL [--channels 8]\n"
                 "                   [--rate 48000] [--period 256] [--seconds 10] [--report FICHIER.json]\n"
                 "SEL : numéro affiché par « list », ou partie du nom (sans tenir compte de la casse).\n"
                 "Ctrl+C arrête la mesure et écrit le rapport.\n");
}

std::optional<Options> parse(int argc, char** argv)
{
    if (argc < 2)
        return std::nullopt;
    Options o;
    o.command = argv[1];
    if (o.command == "multichannel") {
        o.channels = 8;
        o.seconds = 10;
    }
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "Valeur manquante après %s\n", a.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--backend") o.backend = value();
        else if (a == "--device") o.devices.push_back(value());
        else if (a == "--play") o.playDevice = value();
        else if (a == "--record") o.recordDevice = value();
        else if (a == "--channels") o.channels = std::stoi(value());
        else if (a == "--rate") o.rate = std::stoi(value());
        else if (a == "--period") o.period = std::stoi(value());
        else if (a == "--seconds") o.seconds = std::stod(value());
        else if (a == "--voices") o.voices = std::stoi(value());
        else if (a == "--report") o.report = value();
        else {
            std::fprintf(stderr, "Option inconnue : %s\n", a.c_str());
            return std::nullopt;
        }
    }
    if (o.channels < 1 || o.channels > 32 || o.rate < 8000 || o.period < 16 || o.voices < 1 || o.voices > 512) {
        std::fprintf(stderr, "Valeur hors limites (canaux 1-32, fréquence ≥ 8000, période ≥ 16, voix 1-512).\n");
        return std::nullopt;
    }
    return o;
}

// ---------------------------------------------------------------------------------------------
// Backends et énumération

struct BackendName {
    const char* option;
    ma_backend backend;
};
constexpr BackendName kBackends[] = {
    {"alsa", ma_backend_alsa}, {"pulse", ma_backend_pulseaudio}, {"jack", ma_backend_jack}};

std::optional<ma_backend> backendFromName(const std::string& name)
{
    for (const auto& b : kBackends)
        if (name == b.option)
            return b.backend;
    return std::nullopt;
}

std::string idString(ma_backend backend, const ma_device_id& id)
{
    switch (backend) {
    case ma_backend_alsa: return id.alsa;
    case ma_backend_pulseaudio: return id.pulse;
    case ma_backend_jack: return std::to_string(id.jack);
    default: return "?";
    }
}

std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string jsonEscape(const std::string& s)
{
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (static_cast<unsigned char>(c) < 0x20) { char buf[8]; std::snprintf(buf, sizeof buf, "\\u%04x", c); out += buf; }
        else out += c;
    }
    return out;
}

const char* formatName(ma_format f)
{
    switch (f) {
    case ma_format_u8: return "u8";
    case ma_format_s16: return "s16";
    case ma_format_s24: return "s24";
    case ma_format_s32: return "s32";
    case ma_format_f32: return "f32";
    default: return "tout";
    }
}

// Contexte miniaudio d'un seul backend.
struct Context {
    ma_backend backend;
    ma_context ctx{};
    bool ok = false;
    std::string error;

    explicit Context(ma_backend b) : backend(b)
    {
        ma_context_config config = ma_context_config_init();
        config.pulse.pApplicationName = "audio-probe (Cueba - Libre)";
        config.jack.pClientName = "audio-probe";
        const ma_result r = ma_context_init(&backend, 1, &config, &ctx);
        ok = r == MA_SUCCESS;
        if (!ok)
            error = ma_result_description(r);
    }
    ~Context()
    {
        if (ok)
            ma_context_uninit(&ctx);
    }
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
};

struct DeviceEntry {
    ma_device_id id;
    std::string name;
    std::string idText;
    bool isDefault = false;
    std::string formats; // formats natifs annoncés
};

// Liste réelle des périphériques, telle que le backend la renvoie (jamais complétée).
bool enumerate(Context& c, std::vector<DeviceEntry>& playback, std::vector<DeviceEntry>& capture, bool details)
{
    ma_device_info* p = nullptr;
    ma_device_info* q = nullptr;
    ma_uint32 pc = 0, qc = 0;
    if (ma_context_get_devices(&c.ctx, &p, &pc, &q, &qc) != MA_SUCCESS)
        return false;
    auto fill = [&](ma_device_info* infos, ma_uint32 count, ma_device_type type, std::vector<DeviceEntry>& out) {
        out.clear();
        for (ma_uint32 i = 0; i < count; ++i) {
            DeviceEntry e{infos[i].id, infos[i].name, idString(c.backend, infos[i].id), infos[i].isDefault != 0, {}};
            if (details) {
                ma_device_info full{};
                if (ma_context_get_device_info(&c.ctx, type, &infos[i].id, &full) == MA_SUCCESS) {
                    std::ostringstream f;
                    for (ma_uint32 k = 0; k < full.nativeDataFormatCount && k < 64; ++k) {
                        const auto& d = full.nativeDataFormats[k];
                        f << (k ? ", " : "") << formatName(d.format) << '/'
                          << (d.channels ? std::to_string(d.channels) + "c" : std::string("tout")) << '/'
                          << (d.sampleRate ? std::to_string(d.sampleRate) + "Hz" : std::string("tout"));
                    }
                    e.formats = f.str();
                } else {
                    e.formats = "(détails indisponibles)";
                }
            }
            out.push_back(std::move(e));
        }
    };
    fill(p, pc, ma_device_type_playback, playback);
    fill(q, qc, ma_device_type_capture, capture);
    return true;
}

// Sélection : numéro de la liste, ou partie du nom, ou identifiant exact.
std::optional<DeviceEntry> select(const std::vector<DeviceEntry>& list, const std::string& sel, const char* what)
{
    if (!sel.empty() && std::all_of(sel.begin(), sel.end(), ::isdigit)) {
        const size_t i = std::stoul(sel);
        if (i < list.size())
            return list[i];
    }
    std::vector<const DeviceEntry*> matches;
    for (const auto& e : list)
        if (e.idText == sel || lower(e.name).find(lower(sel)) != std::string::npos)
            matches.push_back(&e);
    if (matches.size() == 1)
        return *matches.front();
    std::fprintf(stderr, "%s « %s » : %s.\n", what, sel.c_str(),
                 matches.empty() ? "aucun périphérique ne correspond" : "plusieurs périphériques correspondent");
    for (size_t i = 0; i < list.size(); ++i)
        std::fprintf(stderr, "  [%zu] %s\n", i, list[i].name.c_str());
    return std::nullopt;
}

// ---------------------------------------------------------------------------------------------
// P1 : list

int cmdList(const Options& o)
{
    std::ostringstream json;
    json << "{\n  \"commande\": \"list\",\n  \"miniaudio\": \"" << MA_VERSION_STRING << "\",\n  \"backends\": [\n";
    bool firstBackend = true;
    for (const auto& b : kBackends) {
        if (o.backend != "all" && o.backend != b.option)
            continue;
        Context c(b.backend);
        std::printf("\n== Backend %s (%s)\n", b.option, ma_get_backend_name(b.backend));
        json << (firstBackend ? "" : ",\n") << "    {\"backend\": \"" << b.option << "\", ";
        firstBackend = false;
        if (!c.ok) {
            std::printf("   indisponible : %s\n", c.error.c_str());
            json << "\"disponible\": false, \"erreur\": \"" << jsonEscape(c.error) << "\"}";
            continue;
        }
        std::vector<DeviceEntry> playback, capture;
        if (!enumerate(c, playback, capture, true)) {
            std::printf("   énumération impossible\n");
            json << "\"disponible\": true, \"erreur\": \"énumération impossible\"}";
            continue;
        }
        json << "\"disponible\": true,\n";
        auto print = [&](const char* title, const std::vector<DeviceEntry>& list, const char* key, bool last) {
            std::printf("  %s (%zu)\n", title, list.size());
            json << "      \"" << key << "\": [";
            for (size_t i = 0; i < list.size(); ++i) {
                const auto& e = list[i];
                std::printf("   [%zu]%s %s\n        id : %s\n        formats : %s\n", i, e.isDefault ? " (défaut)" : "",
                            e.name.c_str(), e.idText.c_str(), e.formats.c_str());
                json << (i ? ",\n" : "\n") << "        {\"index\": " << i << ", \"nom\": \"" << jsonEscape(e.name)
                     << "\", \"id\": \"" << jsonEscape(e.idText) << "\", \"defaut\": " << (e.isDefault ? "true" : "false")
                     << ", \"formats\": \"" << jsonEscape(e.formats) << "\"}";
            }
            json << "]" << (last ? "\n" : ",\n");
        };
        print("Sorties", playback, "sorties", false);
        print("Entrées", capture, "entrees", true);
        json << "    }";
    }
    json << "\n  ]\n}\n";
    if (!o.report.empty()) {
        std::ofstream(o.report) << json.str();
        std::printf("\nRapport écrit : %s\n", o.report.c_str());
    }
    std::printf("\nÀ comparer avec : pactl list short sinks ; aplay -l ; pw-cli ls Node\n");
    return 0;
}

// ---------------------------------------------------------------------------------------------
// Mesures dans les callbacks (atomiques seulement)

struct Stats {
    std::atomic<std::uint64_t> callbacks{0};
    std::atomic<std::uint64_t> frames{0};
    std::atomic<std::int64_t> firstNs{0};
    std::atomic<std::int64_t> lastStartNs{0};
    std::atomic<std::int64_t> maxCallbackNs{0};
    std::atomic<std::int64_t> sumCallbackNs{0};
    std::atomic<std::int64_t> maxIntervalNs{0};
    std::atomic<std::uint64_t> late{0}; // intervalle > 1,5 × la durée du tampon précédent
    std::atomic<std::uint32_t> minFrames{UINT32_MAX};
    std::atomic<std::uint32_t> maxFrames{0};
    std::atomic<std::int64_t> prevFramesNs{0}; // durée du tampon précédent
    // Paire (instant de fin de callback, trames cumulées), publiée par un compteur de séquence.
    std::atomic<std::uint64_t> seq{0};
    std::atomic<std::int64_t> pairNs{0};
    std::atomic<std::uint64_t> pairFrames{0};
};

void storeMax(std::atomic<std::int64_t>& a, std::int64_t v)
{
    std::int64_t cur = a.load(std::memory_order_relaxed);
    while (v > cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {
    }
}

// Messages du backend qui signalent une sous-alimentation (miniaudio n'a pas de compteur de xruns :
// c'est l'une des deux mesures, avec les callbacks en retard ; pw-top donne la vue de PipeWire).
std::atomic<std::uint64_t> g_xrunLogs{0};
std::atomic<std::uint64_t> g_warnLogs{0};
char g_lastWarning[256] = {0};
std::atomic<bool> g_lastWarningBusy{false};

void onLog(void*, ma_uint32 level, const char* message)
{
    if (level > MA_LOG_LEVEL_WARNING)
        return;
    ++g_warnLogs;
    const char* keys[] = {"underrun", "xrun", "overrun", "EPIPE", "Underrun", "XRUN"};
    for (const char* k : keys)
        if (std::strstr(message, k)) {
            ++g_xrunLogs;
            break;
        }
    bool expected = false;
    if (g_lastWarningBusy.compare_exchange_strong(expected, true)) {
        std::strncpy(g_lastWarning, message, sizeof g_lastWarning - 1);
        g_lastWarningBusy = false;
    }
}

// Table d'onde préallouée (sinusoïde), lue avec interpolation linéaire : coût proche d'un
// vrai mixage (lecture de tampon, gain par canal), sans appel à sin() par échantillon.
constexpr int kTableSize = 4096;
struct Wavetable {
    std::vector<float> data = std::vector<float>(kTableSize + 1);
    Wavetable()
    {
        for (int i = 0; i <= kTableSize; ++i)
            data[static_cast<size_t>(i)] = static_cast<float>(std::sin(2.0 * M_PI * i / kTableSize));
    }
};
const Wavetable g_table;

struct Voice {
    double phase = 0;
    double step = 0;          // incrément de phase par trame (en entrées de table)
    std::vector<float> gains; // gain par canal de sortie (préalloué)
};

// Le backend PulseAudio de miniaudio n'utilise pas pChannelMap pour la carte demandée au
// serveur : il prend pa_channel_map_init_extend(config.pulse.channelMap), « AIFF » par défaut,
// qui donne pour 8 canaux un ordre non standard (FL, FLC, FC, FR, FRC, RC, AUX0, AUX1) que
// PipeWire remixe (constaté en P3 le 2026-11-22). WAVEEX (3) donne FLC/FRC au lieu de SL/SR
// pour 8 canaux, encore remixés. ALSA (1) donne les 8 positions du 7.1 (FL, FR, RL, RR, FC, LFE,
// SL, SR) : miniaudio n'a plus qu'à permuter, sans aucun mélange.
constexpr int kPulseChannelMapDef = 1;

struct Notifications {
    std::atomic<std::uint64_t> started{0}, stopped{0}, rerouted{0}, interruptions{0};
    std::atomic<std::int64_t> firstStoppedNs{0}, firstReroutedNs{0};
};

// Un périphérique de sortie ouvert pour la mesure.
struct Output {
    DeviceEntry entry;
    double baseFrequency = 440;
    ma_device device{};
    bool open = false;
    Stats stats;
    Notifications notes;
    std::vector<Voice> voices;
    int channels = 2;
    int rate = 48000;
    // Débranchement / rebranchement, vus par l'énumération (thread principal).
    bool present = true;
    std::int64_t disappearedNs = 0, reappearedNs = 0, reopenedNs = 0;
    std::uint64_t reopenCount = 0;
    std::string internal; // format réellement ouvert
    ma_channel channelMap[MA_MAX_CHANNELS] = {}; // carte de canaux explicite (voir openOutput)
    // Fermeture / réouverture faites dans un thread à part : un appel de miniaudio qui ne rend
    // pas la main ne bloque ni l'affichage ni le rapport (constaté en P5 le 2026-11-22).
    std::thread worker;
    std::atomic<bool> busy{false};
    std::string busyWhat;               // écrit avant busy = true, lu par le thread principal
    std::int64_t busyStartNs = 0;
    bool blockedReported = false;
    bool pendingReopen = false;
    std::int64_t closedNs = 0;          // fin de la fermeture après la disparition
    std::string reopenError;            // écrit par le thread avant busy = false
    std::atomic<std::int64_t> reopenDoneNs{0};
    // Points (temps, trames) relevés chaque seconde pour la régression de dérive (thread principal).
    std::vector<std::pair<double, double>> points;
};

void playbackCallback(ma_device* device, void* out, const void*, ma_uint32 frameCount)
{
    auto* o = static_cast<Output*>(device->pUserData);
    const std::int64_t start = nowNs();
    Stats& s = o->stats;
    const std::int64_t prevStart = s.lastStartNs.exchange(start, std::memory_order_relaxed);
    if (prevStart == 0) {
        s.firstNs = start;
    } else {
        const std::int64_t interval = start - prevStart;
        storeMax(s.maxIntervalNs, interval);
        const std::int64_t prevDur = s.prevFramesNs.load(std::memory_order_relaxed);
        if (prevDur > 0 && interval > prevDur * 3 / 2)
            s.late.fetch_add(1, std::memory_order_relaxed);
    }
    s.prevFramesNs.store(static_cast<std::int64_t>(frameCount) * 1000000000LL / o->rate, std::memory_order_relaxed);

    auto* buffer = static_cast<float*>(out);
    const int ch = o->channels;
    std::fill(buffer, buffer + static_cast<size_t>(frameCount) * static_cast<size_t>(ch), 0.0f);
    for (Voice& v : o->voices) {
        double phase = v.phase;
        for (ma_uint32 f = 0; f < frameCount; ++f) {
            const int i = static_cast<int>(phase);
            const float frac = static_cast<float>(phase - i);
            const float sample = g_table.data[static_cast<size_t>(i)] +
                                 frac * (g_table.data[static_cast<size_t>(i) + 1] - g_table.data[static_cast<size_t>(i)]);
            float* frame = buffer + static_cast<size_t>(f) * static_cast<size_t>(ch);
            for (int c = 0; c < ch; ++c)
                frame[c] += sample * v.gains[static_cast<size_t>(c)];
            phase += v.step;
            if (phase >= kTableSize)
                phase -= kTableSize;
        }
        v.phase = phase;
    }

    const std::int64_t end = nowNs();
    storeMax(s.maxCallbackNs, end - start);
    s.sumCallbackNs.fetch_add(end - start, std::memory_order_relaxed);
    s.callbacks.fetch_add(1, std::memory_order_relaxed);
    const std::uint64_t total = s.frames.fetch_add(frameCount, std::memory_order_relaxed) + frameCount;
    std::uint32_t cur = s.minFrames.load(std::memory_order_relaxed);
    while (frameCount < cur && !s.minFrames.compare_exchange_weak(cur, frameCount, std::memory_order_relaxed)) {
    }
    cur = s.maxFrames.load(std::memory_order_relaxed);
    while (frameCount > cur && !s.maxFrames.compare_exchange_weak(cur, frameCount, std::memory_order_relaxed)) {
    }
    // Publication de la paire (instant, trames cumulées) : compteur impair pendant l'écriture.
    s.seq.fetch_add(1, std::memory_order_release);
    s.pairNs.store(start, std::memory_order_relaxed);
    s.pairFrames.store(total - frameCount, std::memory_order_relaxed);
    s.seq.fetch_add(1, std::memory_order_release);
}

void notificationCallback(const ma_device_notification* n)
{
    auto* o = static_cast<Output*>(n->pDevice->pUserData);
    const std::int64_t t = nowNs();
    switch (n->type) {
    case ma_device_notification_type_started: ++o->notes.started; break;
    case ma_device_notification_type_stopped:
        if (o->notes.stopped++ == 0)
            o->notes.firstStoppedNs = t;
        break;
    case ma_device_notification_type_rerouted:
        if (o->notes.rerouted++ == 0)
            o->notes.firstReroutedNs = t;
        break;
    case ma_device_notification_type_interruption_began:
    case ma_device_notification_type_interruption_ended: ++o->notes.interruptions; break;
    default: break;
    }
}

std::string openOutput(Context& c, Output& o, const Options& opt)
{
    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.pDeviceID = &o.entry.id;
    config.playback.format = ma_format_f32;
    config.playback.channels = static_cast<ma_uint32>(opt.channels);
    // Carte de canaux standard donnée explicitement : sans elle, le backend PulseAudio de
    // miniaudio annonce une carte non standard pour 8 canaux, et PipeWire remixe (constaté en P3).
    ma_channel_map_init_standard(ma_standard_channel_map_default, o.channelMap, MA_MAX_CHANNELS,
                                 static_cast<ma_uint32>(opt.channels));
    config.playback.pChannelMap = o.channelMap;
    config.pulse.channelMap = kPulseChannelMapDef;
    config.sampleRate = static_cast<ma_uint32>(opt.rate);
    config.periodSizeInFrames = static_cast<ma_uint32>(opt.period);
    config.performanceProfile = ma_performance_profile_low_latency;
    config.noFixedSizedCallback = MA_TRUE; // cadence réelle du périphérique, sans tampon intermédiaire
    config.noClip = MA_TRUE;
    config.dataCallback = playbackCallback;
    config.notificationCallback = notificationCallback;
    config.pUserData = &o;
    const ma_result r = ma_device_init(&c.ctx, &config, &o.device);
    if (r != MA_SUCCESS)
        return ma_result_description(r);
    const auto& pb = o.device.playback;
    std::ostringstream info;
    info << "interne " << formatName(pb.internalFormat) << ", " << pb.internalChannels << " canaux, "
         << pb.internalSampleRate << " Hz, période " << pb.internalPeriodSizeInFrames << " trames × "
         << pb.internalPeriods;
    if (pb.internalChannels != static_cast<ma_uint32>(opt.channels))
        info << " — ATTENTION : canaux convertis par miniaudio (" << opt.channels << " demandés)";
    if (pb.internalSampleRate != static_cast<ma_uint32>(opt.rate))
        info << " — ATTENTION : fréquence rééchantillonnée par miniaudio (" << opt.rate << " Hz demandés)";
    o.internal = info.str();
    if (ma_device_start(&o.device) != MA_SUCCESS) {
        ma_device_uninit(&o.device);
        return "démarrage impossible";
    }
    o.open = true;
    return {};
}

void closeOutput(Output& o)
{
    if (o.open) {
        ma_device_uninit(&o.device);
        o.open = false;
    }
}

// Lecture cohérente de la paire (instant, trames).
bool readPair(const Stats& s, std::int64_t& ns, std::uint64_t& frames)
{
    for (int tries = 0; tries < 100; ++tries) {
        const std::uint64_t a = s.seq.load(std::memory_order_acquire);
        if (a & 1)
            continue;
        ns = s.pairNs.load(std::memory_order_relaxed);
        frames = s.pairFrames.load(std::memory_order_relaxed);
        if (s.seq.load(std::memory_order_acquire) == a)
            return ns != 0;
    }
    return false;
}

// Pente (trames / seconde) par moindres carrés, et écart-type des résidus (en trames).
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

// ---------------------------------------------------------------------------------------------
// P2, P4, P5, P6 : play

int cmdPlay(const Options& opt)
{
    const auto backend = backendFromName(opt.backend);
    if (!backend || opt.devices.empty()) {
        usage();
        return 2;
    }
    Context c(*backend);
    Context watcher(*backend); // énumération séparée pour suivre les débranchements
    if (!c.ok || !watcher.ok) {
        std::fprintf(stderr, "Backend %s indisponible : %s\n", opt.backend.c_str(), c.error.c_str());
        return 1;
    }
    ma_log_register_callback(ma_context_get_log(&c.ctx), ma_log_callback_init(onLog, nullptr));
    std::vector<DeviceEntry> playback, capture;
    if (!enumerate(c, playback, capture, false)) {
        std::fprintf(stderr, "Énumération impossible.\n");
        return 1;
    }
    std::vector<std::unique_ptr<Output>> outputs;
    for (size_t k = 0; k < opt.devices.size(); ++k) {
        auto entry = select(playback, opt.devices[k], "Sortie");
        if (!entry)
            return 2;
        auto o = std::make_unique<Output>();
        o->entry = *entry;
        o->channels = opt.channels;
        o->rate = opt.rate;
        o->baseFrequency = 440.0 + 220.0 * static_cast<double>(k); // une hauteur différente par périphérique
        // Voix préparées avant l'ouverture : rien n'est alloué dans le callback.
        for (int v = 0; v < opt.voices; ++v) {
            Voice voice;
            const double f = o->baseFrequency * (1.0 + 0.003 * v);
            voice.step = f * kTableSize / opt.rate;
            voice.gains.assign(static_cast<size_t>(opt.channels), static_cast<float>(0.2 / opt.voices));
            o->voices.push_back(std::move(voice));
        }
        outputs.push_back(std::move(o));
    }
    for (auto& o : outputs) {
        const std::string err = openOutput(c, *o, opt);
        if (!err.empty()) {
            std::fprintf(stderr, "Ouverture de « %s » impossible : %s\n", o->entry.name.c_str(), err.c_str());
            return 1;
        }
        std::printf("Ouvert : %s (%.0f Hz) — %s\n", o->entry.name.c_str(), o->baseFrequency, o->internal.c_str());
    }

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    const std::int64_t t0 = nowNs();
    const auto at = [&](std::int64_t ns) { return ns ? (ns - t0) / 1e9 : -1.0; };

    // Lance un travail de fermeture / réouverture dans le thread de la sortie.
    const auto launch = [&](Output& o, const char* what, std::function<void()> job) {
        if (o.worker.joinable())
            o.worker.join(); // le précédent est terminé (busy == false)
        o.busyWhat = what;
        o.busyStartNs = nowNs();
        o.blockedReported = false;
        o.busy = true;
        o.worker = std::thread([&o, job = std::move(job)] {
            job();
            o.busy.store(false, std::memory_order_release);
        });
    };

    // Rapport, réécrit toutes les 10 s : il reste disponible même si un appel se bloque.
    const auto writeReport = [&](bool final) {
        const double elapsed = (nowNs() - t0) / 1e9;
        std::ostringstream json;
        json << "{\n  \"commande\": \"play\",\n  \"miniaudio\": \"" << MA_VERSION_STRING << "\",\n  \"backend\": \""
             << opt.backend << "\",\n  \"final\": " << (final ? "true" : "false") << ",\n  \"demande\": {\"canaux\": "
             << opt.channels << ", \"frequence\": " << opt.rate << ", \"periode\": " << opt.period
             << ", \"voix\": " << opt.voices << "},\n  \"duree_s\": " << elapsed
             << ",\n  \"messages_xrun_du_backend\": " << g_xrunLogs.load() << ",\n  \"avertissements_du_backend\": "
             << g_warnLogs.load() << ",\n  \"dernier_avertissement\": \"" << jsonEscape(g_lastWarning)
             << "\",\n  \"peripheriques\": [\n";
        std::vector<double> ppms;
        if (final)
            std::printf("\n===== Résultats (%.0f s, %s, période demandée %d trames, %d voix) =====\n", elapsed,
                        opt.backend.c_str(), opt.period, opt.voices);
        for (size_t k = 0; k < outputs.size(); ++k) {
            const Output& o = *outputs[k];
            const Stats& s = o.stats;
            const auto [slope, residual] = regression(o.points);
            const double ppm = slope > 0 ? (slope / opt.rate - 1.0) * 1e6 : 0;
            ppms.push_back(ppm);
            const double periodNs = s.maxFrames.load() ? s.maxFrames.load() * 1e9 / opt.rate : 0;
            const double loadMax = periodNs > 0 ? s.maxCallbackNs.load() / periodNs * 100 : 0;
            const double avgCb =
                s.callbacks ? static_cast<double>(s.sumCallbackNs.load()) / static_cast<double>(s.callbacks.load()) : 0;
            const bool blocked = o.busy.load() && nowNs() - o.busyStartNs > 5'000'000'000LL;
            const std::int64_t reopened = o.busy.load() ? 0 : o.reopenDoneNs.load();
            if (final) {
                std::printf("\n%s\n  %s\n  callbacks %llu, trames par callback %u à %u, en retard %llu, intervalle "
                            "max %.2f ms\n  callback moyen %.1f µs, max %.1f µs (%.1f %% de la période)\n"
                            "  dérive / horloge système : %+.2f ppm (résidu %.1f trames, %zu points)\n"
                            "  notifications : démarré %llu, arrêté %llu, rerouté %llu, interruptions %llu\n",
                            o.entry.name.c_str(), o.internal.c_str(), static_cast<unsigned long long>(s.callbacks.load()),
                            s.minFrames.load() == UINT32_MAX ? 0 : s.minFrames.load(), s.maxFrames.load(),
                            static_cast<unsigned long long>(s.late.load()), s.maxIntervalNs.load() / 1e6, avgCb / 1e3,
                            s.maxCallbackNs.load() / 1e3, loadMax, ppm, residual, o.points.size(),
                            static_cast<unsigned long long>(o.notes.started.load()),
                            static_cast<unsigned long long>(o.notes.stopped.load()),
                            static_cast<unsigned long long>(o.notes.rerouted.load()),
                            static_cast<unsigned long long>(o.notes.interruptions.load()));
                if (o.disappearedNs)
                    std::printf("  débranchement : disparu à %.1f s, arrêt notifié à %.1f s, fermé à %.1f s, réapparu à "
                                "%.1f s, rouvert à %.1f s%s\n",
                                at(o.disappearedNs), at(o.notes.firstStoppedNs), at(o.closedNs), at(o.reappearedNs),
                                at(reopened), blocked ? ("  — BLOQUÉ dans " + o.busyWhat).c_str() : "");
            }
            json << (k ? ",\n" : "") << "    {\"nom\": \"" << jsonEscape(o.entry.name) << "\", \"id\": \""
                 << jsonEscape(o.entry.idText) << "\", \"interne\": \"" << jsonEscape(o.internal)
                 << "\", \"callbacks\": " << s.callbacks.load() << ", \"trames_min\": "
                 << (s.minFrames.load() == UINT32_MAX ? 0 : s.minFrames.load()) << ", \"trames_max\": "
                 << s.maxFrames.load() << ", \"en_retard\": " << s.late.load() << ", \"intervalle_max_ms\": "
                 << s.maxIntervalNs.load() / 1e6 << ", \"callback_moyen_us\": " << avgCb / 1e3
                 << ", \"callback_max_us\": " << s.maxCallbackNs.load() / 1e3 << ", \"charge_max_pct\": " << loadMax
                 << ", \"derive_ppm\": " << ppm << ", \"residu_trames\": " << residual << ", \"points\": "
                 << o.points.size() << ", \"notifications\": {\"demarre\": " << o.notes.started.load()
                 << ", \"arrete\": " << o.notes.stopped.load() << ", \"reroute\": " << o.notes.rerouted.load()
                 << ", \"interruptions\": " << o.notes.interruptions.load() << "}, \"disparu_s\": "
                 << at(o.disappearedNs) << ", \"arret_notifie_s\": " << at(o.notes.firstStoppedNs)
                 << ", \"ferme_s\": " << at(o.closedNs) << ", \"reapparu_s\": " << at(o.reappearedNs)
                 << ", \"rouvert_s\": " << at(reopened) << ", \"erreur_reouverture\": \""
                 << jsonEscape(o.busy.load() ? std::string() : o.reopenError) << "\", \"bloque_dans\": \""
                 << (blocked ? jsonEscape(o.busyWhat) : std::string()) << "\", \"bloque_depuis_s\": "
                 << (blocked ? (nowNs() - o.busyStartNs) / 1e9 : 0) << "}";
        }
        json << "\n  ]";
        if (ppms.size() >= 2) {
            const double diff = ppms[1] - ppms[0];
            if (final)
                std::printf("\nDérive entre « %s » et « %s » : %+.2f ppm, soit %+.1f ms par heure\n",
                            outputs[0]->entry.name.c_str(), outputs[1]->entry.name.c_str(), diff, diff * 3.6);
            json << ",\n  \"derive_entre_0_et_1_ppm\": " << diff << ", \"derive_ms_par_heure\": " << diff * 3.6;
        }
        json << "\n}\n";
        if (final)
            std::printf("\nMessages de sous-alimentation du backend : %llu (avertissements : %llu)%s%s\n",
                        static_cast<unsigned long long>(g_xrunLogs.load()),
                        static_cast<unsigned long long>(g_warnLogs.load()), g_lastWarning[0] ? " ; dernier : " : "",
                        g_lastWarning);
        if (!opt.report.empty()) {
            std::ofstream(opt.report) << json.str();
            if (final)
                std::printf("Rapport écrit : %s\n", opt.report.c_str());
        }
    };

    std::int64_t nextStatus = t0 + 10'000'000'000LL;
    std::printf("Mesure pendant %.0f s (Ctrl+C pour arrêter plus tôt).\n", opt.seconds);
    while (!g_stop && (nowNs() - t0) < static_cast<std::int64_t>(opt.seconds * 1e9)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        const std::int64_t now = nowNs();
        std::vector<DeviceEntry> pNow, cNow;
        const bool listed = enumerate(watcher, pNow, cNow, false);
        for (auto& op : outputs) {
            Output& o = *op;
            // Fin d'un travail : compte rendu.
            if (!o.busy.load(std::memory_order_acquire) && o.worker.joinable()) {
                o.worker.join();
                if (o.busyWhat == "fermeture") {
                    o.closedNs = nowNs();
                    std::printf("[%7.1f s] %s : fermé après la disparition\n", at(o.closedNs), o.entry.name.c_str());
                } else if (o.reopenError.empty()) {
                    std::printf("[%7.1f s] %s : rouvert\n", at(o.reopenDoneNs.load()), o.entry.name.c_str());
                } else {
                    std::printf("[%7.1f s] %s : réouverture impossible (%s)\n", at(nowNs()), o.entry.name.c_str(),
                                o.reopenError.c_str());
                }
            }
            if (o.busy.load() && !o.blockedReported && now - o.busyStartNs > 5'000'000'000LL) {
                o.blockedReported = true;
                std::printf("[%7.1f s] %s : BLOQUÉ — miniaudio ne rend pas la main (%s) depuis plus de 5 s\n", at(now),
                            o.entry.name.c_str(), o.busyWhat.c_str());
            }
            if (!listed)
                continue;
            // Débranchement / rebranchement : présence dans l'énumération réelle.
            const auto found = std::find_if(pNow.begin(), pNow.end(),
                                            [&](const DeviceEntry& e) { return e.idText == o.entry.idText; });
            const bool present = found != pNow.end();
            if (o.present && !present) {
                o.disappearedNs = now;
                std::printf("[%7.1f s] %s : DISPARU de l'énumération ; fermeture…\n", at(now), o.entry.name.c_str());
                if (!o.busy.load())
                    launch(o, "fermeture", [&o] { closeOutput(o); });
            } else if (!o.present && present) {
                o.reappearedNs = now;
                o.entry.id = found->id;
                o.pendingReopen = true;
                std::printf("[%7.1f s] %s : RÉAPPARU\n", at(now), o.entry.name.c_str());
            }
            o.present = present;
            if (o.pendingReopen && !o.busy.load()) {
                o.pendingReopen = false;
                std::printf("[%7.1f s] %s : réouverture…\n", at(nowNs()), o.entry.name.c_str());
                launch(o, "réouverture", [&o, &c, &opt] {
                    closeOutput(o);
                    o.reopenError = openOutput(c, o, opt);
                    if (o.reopenError.empty())
                        o.reopenDoneNs = nowNs();
                });
            }
        }
        // Points pour la dérive (P6), une fois par seconde environ.
        for (auto& o : outputs) {
            std::int64_t ns;
            std::uint64_t frames;
            if (!o->busy.load() && o->open && o->present && readPair(o->stats, ns, frames) &&
                (o->points.empty() || (ns - t0) / 1e9 - o->points.back().first >= 1.0))
                o->points.emplace_back((ns - t0) / 1e9, static_cast<double>(frames));
        }
        if (now >= nextStatus) {
            nextStatus += 10'000'000'000LL;
            for (auto& o : outputs)
                std::printf("[%7.1f s] %-40.40s callbacks %8llu  en retard %4llu  callback max %6.0f µs  "
                            "journal xrun %llu%s\n",
                            at(now), o->entry.name.c_str(), static_cast<unsigned long long>(o->stats.callbacks.load()),
                            static_cast<unsigned long long>(o->stats.late.load()), o->stats.maxCallbackNs.load() / 1e3,
                            static_cast<unsigned long long>(g_xrunLogs.load()), o->busy.load() ? "  (occupé)" : "");
            std::fflush(stdout);
            writeReport(false);
        }
    }

    // Fin : une sortie encore bloquée dans miniaudio n'est pas attendue (le processus se termine
    // sans la fermer) ; les autres sont fermées normalement.
    bool anyBlocked = false;
    for (auto& o : outputs) {
        if (o->busy.load()) {
            anyBlocked = true;
            continue;
        }
        if (o->worker.joinable())
            o->worker.join();
    }
    writeReport(true);
    std::fflush(stdout);
    if (anyBlocked) {
        std::printf("Une sortie est restée bloquée dans miniaudio : arrêt forcé du processus.\n");
        std::fflush(stdout);
        std::_Exit(4);
    }
    for (auto& o : outputs)
        closeOutput(*o);
    return 0;
}

// ---------------------------------------------------------------------------------------------
// P3 : multichannel

struct Capture {
    std::vector<float> samples; // préalloué : secondes × fréquence × canaux
    std::atomic<size_t> written{0};
    int channels = 8;
};

void captureCallback(ma_device* device, void*, const void* in, ma_uint32 frameCount)
{
    auto* cap = static_cast<Capture*>(device->pUserData);
    const size_t n = static_cast<size_t>(frameCount) * static_cast<size_t>(cap->channels);
    const size_t at = cap->written.load(std::memory_order_relaxed);
    const size_t room = cap->samples.size() - at;
    const size_t copy = std::min(n, room);
    std::memcpy(cap->samples.data() + at, in, copy * sizeof(float));
    cap->written.store(at + copy, std::memory_order_release);
}

// Amplitude d'une sinusoïde de fréquence f dans un canal (Goertzel).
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

int cmdMultichannel(const Options& opt)
{
    const auto backend = backendFromName(opt.backend);
    if (!backend || opt.playDevice.empty() || opt.recordDevice.empty()) {
        usage();
        return 2;
    }
    Context c(*backend);
    if (!c.ok) {
        std::fprintf(stderr, "Backend %s indisponible : %s\n", opt.backend.c_str(), c.error.c_str());
        return 1;
    }
    std::vector<DeviceEntry> playback, capture;
    if (!enumerate(c, playback, capture, false))
        return 1;
    const auto play = select(playback, opt.playDevice, "Sortie");
    const auto rec = select(capture, opt.recordDevice, "Entrée");
    if (!play || !rec)
        return 2;

    // Une fréquence par canal : 500, 750, 1000… Hz, à −12 dBFS.
    const int ch = opt.channels;
    std::vector<double> freqs;
    for (int k = 0; k < ch; ++k)
        freqs.push_back(500.0 + 250.0 * k);
    Output out;
    out.entry = *play;
    out.channels = ch;
    out.rate = opt.rate;
    for (int k = 0; k < ch; ++k) {
        Voice v;
        v.step = freqs[static_cast<size_t>(k)] * kTableSize / opt.rate;
        v.gains.assign(static_cast<size_t>(ch), 0.0f);
        v.gains[static_cast<size_t>(k)] = 0.25f;
        out.voices.push_back(std::move(v));
    }

    Capture cap;
    cap.channels = ch;
    cap.samples.assign(static_cast<size_t>((opt.seconds + 2) * opt.rate) * static_cast<size_t>(ch), 0.0f);
    ma_device recDevice{};
    ma_device_config rc = ma_device_config_init(ma_device_type_capture);
    rc.capture.pDeviceID = &rec->id;
    rc.capture.format = ma_format_f32;
    rc.capture.channels = static_cast<ma_uint32>(ch);
    ma_channel recMap[MA_MAX_CHANNELS] = {};
    ma_channel_map_init_standard(ma_standard_channel_map_default, recMap, MA_MAX_CHANNELS, static_cast<ma_uint32>(ch));
    rc.capture.pChannelMap = recMap;
    rc.pulse.channelMap = kPulseChannelMapDef;
    rc.sampleRate = static_cast<ma_uint32>(opt.rate);
    rc.periodSizeInFrames = static_cast<ma_uint32>(opt.period);
    rc.dataCallback = captureCallback;
    rc.pUserData = &cap;
    if (ma_device_init(&c.ctx, &rc, &recDevice) != MA_SUCCESS) {
        std::fprintf(stderr, "Ouverture de l'entrée « %s » impossible.\n", rec->name.c_str());
        return 1;
    }
    std::printf("Entrée : %s — interne %u canaux, %u Hz%s\n", rec->name.c_str(), recDevice.capture.internalChannels,
                recDevice.capture.internalSampleRate,
                recDevice.capture.internalChannels != static_cast<ma_uint32>(ch) ? " — ATTENTION : canaux convertis" : "");
    const std::string err = openOutput(c, out, opt);
    if (!err.empty()) {
        std::fprintf(stderr, "Ouverture de la sortie impossible : %s\n", err.c_str());
        ma_device_uninit(&recDevice);
        return 1;
    }
    std::printf("Sortie : %s — %s\n", out.entry.name.c_str(), out.internal.c_str());
    if (ma_device_start(&recDevice) != MA_SUCCESS) {
        std::fprintf(stderr, "Démarrage de l'enregistrement impossible.\n");
        closeOutput(out);
        ma_device_uninit(&recDevice);
        return 1;
    }
    std::signal(SIGINT, onSignal);
    const std::int64_t t0 = nowNs();
    while (!g_stop && (nowNs() - t0) < static_cast<std::int64_t>(opt.seconds * 1e9))
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    ma_device_uninit(&recDevice);
    closeOutput(out);

    // Analyse : on saute la première seconde (mise en route), puis Goertzel sur chaque canal.
    const size_t frames = cap.written.load() / static_cast<size_t>(ch);
    const size_t first = std::min(frames, static_cast<size_t>(opt.rate));
    const size_t count = frames - first;
    if (count < static_cast<size_t>(opt.rate) / 2) {
        std::fprintf(stderr, "Enregistrement trop court (%zu trames).\n", frames);
        return 1;
    }
    std::ostringstream json;
    json << "{\n  \"commande\": \"multichannel\",\n  \"backend\": \"" << opt.backend << "\",\n  \"sortie\": \""
         << jsonEscape(out.entry.name) << "\",\n  \"sortie_interne\": \"" << jsonEscape(out.internal)
         << "\",\n  \"entree\": \"" << jsonEscape(rec->name) << "\",\n  \"canaux\": [\n";
    std::printf("\n===== Analyse de %zu trames (%d canaux) =====\n", count, ch);
    std::printf("canal  attendu   reçu (fréquence dominante)  niveau      séparation  résultat\n");
    bool allPass = true;
    for (int r = 0; r < ch; ++r) {
        std::vector<double> amp;
        for (double f : freqs)
            amp.push_back(goertzelAmplitude(cap.samples, ch, r, first, count, f, opt.rate));
        const auto dominant = static_cast<int>(std::max_element(amp.begin(), amp.end()) - amp.begin());
        const double own = amp[static_cast<size_t>(r)];
        double other = 1e-12;
        for (int k = 0; k < ch; ++k)
            if (k != r)
                other = std::max(other, amp[static_cast<size_t>(k)]);
        const double separation = 20.0 * std::log10(std::max(own, 1e-12) / other);
        const double levelDb = 20.0 * std::log10(std::max(own, 1e-12));
        const bool pass = dominant == r && separation >= 40.0 && levelDb > -40.0;
        allPass = allPass && pass;
        std::printf("%5d  %6.0f Hz  %6.0f Hz (canal %d)          %6.1f dBFS  %6.1f dB    %s\n", r,
                    freqs[static_cast<size_t>(r)], freqs[static_cast<size_t>(dominant)], dominant, levelDb, separation,
                    pass ? "OK" : "ÉCHEC");
        json << (r ? ",\n" : "") << "    {\"canal\": " << r << ", \"attendu_hz\": " << freqs[static_cast<size_t>(r)]
             << ", \"dominant_canal\": " << dominant << ", \"niveau_dbfs\": " << levelDb
             << ", \"separation_db\": " << separation << ", \"ok\": " << (pass ? "true" : "false") << "}";
    }
    json << "\n  ],\n  \"P3_reussi\": " << (allPass ? "true" : "false") << "\n}\n";
    std::printf("\nP3 (chaque fréquence sur son canal, séparation ≥ 40 dB, niveau > −40 dBFS) : %s\n",
                allPass ? "RÉUSSI" : "ÉCHEC");
    if (!opt.report.empty()) {
        std::ofstream(opt.report) << json.str();
        std::printf("Rapport écrit : %s\n", opt.report.c_str());
    }
    return allPass ? 0 : 3;
}

} // namespace

int main(int argc, char** argv)
{
    const auto opt = parse(argc, argv);
    if (!opt) {
        usage();
        return 2;
    }
    if (opt->command == "list")
        return cmdList(*opt);
    if (opt->command == "play")
        return cmdPlay(*opt);
    if (opt->command == "multichannel")
        return cmdMultichannel(*opt);
    usage();
    return 2;
}
