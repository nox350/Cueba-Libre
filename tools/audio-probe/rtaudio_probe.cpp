// audio-probe-rtaudio : mêmes mesures silencieuses que audio-probe (P1, P3, P5), avec RtAudio 6.
//
//   audio-probe-rtaudio list [--api pulse|jack|alsa|all]
//   audio-probe-rtaudio multichannel --api A --play SEL --record SEL [--channels 8] [--seconds 6]
//   audio-probe-rtaudio hotplug --api A --device SEL [--device SEL...] [--seconds 30] [--report F]
//
// SEL : partie du nom (sans tenir compte de la casse). Les callbacks n'allouent rien et ne
// prennent aucun verrou : ils écrivent des atomiques et des tampons préalloués.

#include "probe_common.h"

#include "RtAudio.h"

#include <atomic>
#include <csignal>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <sstream>
#include <thread>

namespace {

using namespace probe;
std::atomic<bool> g_stop{false};
void onSignal(int) { g_stop = true; }

struct Options {
    std::string command;
    std::string api = "pulse";
    std::vector<std::string> devices;
    std::string play, record, report;
    int channels = 2;
    int rate = 48000;
    unsigned period = 256;
    double seconds = 30;
};

std::optional<Options> parse(int argc, char** argv)
{
    if (argc < 2)
        return std::nullopt;
    Options o;
    o.command = argv[1];
    if (o.command == "multichannel") {
        o.channels = 8;
        o.seconds = 6;
    }
    for (int i = 2; i + 1 < argc; i += 2) {
        const std::string a = argv[i], v = argv[i + 1];
        if (a == "--api") o.api = v;
        else if (a == "--device") o.devices.push_back(v);
        else if (a == "--play") o.play = v;
        else if (a == "--record") o.record = v;
        else if (a == "--channels") o.channels = std::stoi(v);
        else if (a == "--rate") o.rate = std::stoi(v);
        else if (a == "--period") o.period = static_cast<unsigned>(std::stoi(v));
        else if (a == "--seconds") o.seconds = std::stod(v);
        else if (a == "--report") o.report = v;
        else return std::nullopt;
    }
    return o;
}

struct ApiName {
    const char* option;
    RtAudio::Api api;
};
constexpr ApiName kApis[] = {{"alsa", RtAudio::LINUX_ALSA}, {"pulse", RtAudio::LINUX_PULSE}, {"jack", RtAudio::UNIX_JACK}};

std::optional<RtAudio::Api> apiFromName(const std::string& n)
{
    for (const auto& a : kApis)
        if (n == a.option)
            return a.api;
    return std::nullopt;
}

// Messages d'erreur de RtAudio : recopiés sans allocation dans un tampon fixe (le rappel peut
// venir du thread audio).
struct ErrorLog {
    std::atomic<std::uint64_t> count{0};
    std::atomic<std::int64_t> firstNs{0};
    char last[256] = {0};
    std::atomic<bool> busy{false};
    void add(const std::string& text)
    {
        if (count++ == 0)
            firstNs = nowNs();
        bool expected = false;
        if (busy.compare_exchange_strong(expected, true)) {
            std::strncpy(last, text.c_str(), sizeof last - 1);
            busy = false;
        }
    }
};

std::unique_ptr<RtAudio> makeAudio(RtAudio::Api api, ErrorLog* log)
{
    return std::make_unique<RtAudio>(api, [log](RtAudioErrorType, const std::string& text) {
        if (log)
            log->add(text);
    });
}

struct Device {
    unsigned id;
    std::string name;
    unsigned out, in;
    bool isDefaultOut;
};

std::vector<Device> devices(RtAudio& audio)
{
    std::vector<Device> list;
    for (unsigned id : audio.getDeviceIds()) {
        const RtAudio::DeviceInfo info = audio.getDeviceInfo(id);
        list.push_back({id, info.name, info.outputChannels, info.inputChannels, info.isDefaultOutput});
    }
    return list;
}

std::optional<Device> select(const std::vector<Device>& list, const std::string& sel, bool output)
{
    std::vector<const Device*> m;
    for (const auto& d : list)
        if ((output ? d.out : d.in) > 0 && lower(d.name).find(lower(sel)) != std::string::npos)
            m.push_back(&d);
    if (m.size() == 1)
        return *m.front();
    std::fprintf(stderr, "« %s » : %s\n", sel.c_str(), m.empty() ? "aucun périphérique" : "plusieurs périphériques");
    for (const auto& d : list)
        std::fprintf(stderr, "  [%u] %s (sorties %u, entrées %u)\n", d.id, d.name.c_str(), d.out, d.in);
    return std::nullopt;
}

// ---- P1 ----------------------------------------------------------------------------------

int cmdList(const Options& o)
{
    std::printf("RtAudio %s\n", RtAudio::getVersion().c_str());
    for (const auto& a : kApis) {
        if (o.api != "all" && o.api != a.option)
            continue;
        ErrorLog log;
        auto audio = makeAudio(a.api, &log);
        std::printf("\n== API %s (%s)\n", a.option, RtAudio::getApiDisplayName(a.api).c_str());
        if (audio->getCurrentApi() != a.api) {
            std::printf("   indisponible\n");
            continue;
        }
        const auto list = devices(*audio);
        std::printf("   %zu périphériques%s\n", list.size(), log.count ? (std::string(" ; erreur : ") + log.last).c_str() : "");
        for (const auto& d : list)
            std::printf("   [%u]%s %s — sorties %u, entrées %u\n", d.id, d.isDefaultOut ? " (défaut)" : "", d.name.c_str(),
                        d.out, d.in);
    }
    return 0;
}

// ---- Flux de lecture ---------------------------------------------------------------------

struct Stream {
    Device device{};
    std::unique_ptr<RtAudio> audio;
    ErrorLog errors;
    int channels = 2;
    double phase[32] = {};
    double step[32] = {};
    float gain[32] = {};
    std::atomic<std::uint64_t> callbacks{0}, underflows{0};
    std::atomic<std::int64_t> lastCallbackNs{0};
    SchedSample sched;
    // Surveillance du débranchement (thread principal) et travail de fermeture / réouverture.
    bool present = true, pendingReopen = false, blockedReported = false;
    std::int64_t disappearedNs = 0, reappearedNs = 0, closedNs = 0, busyStartNs = 0;
    std::atomic<std::int64_t> reopenedNs{0};
    std::string busyWhat, reopenError;
    std::thread worker;
    std::atomic<bool> busy{false};
    std::uint64_t callbacksAtDisappear = 0;
};

int playCallback(void* out, void*, unsigned frames, double, RtAudioStreamStatus status, void* user)
{
    auto* s = static_cast<Stream*>(user);
    if (status & RTAUDIO_OUTPUT_UNDERFLOW)
        s->underflows.fetch_add(1, std::memory_order_relaxed);
    auto* buffer = static_cast<float*>(out);
    const int ch = s->channels;
    for (unsigned f = 0; f < frames; ++f)
        for (int c = 0; c < ch; ++c) {
            buffer[f * static_cast<unsigned>(ch) + static_cast<unsigned>(c)] =
                s->gain[c] * static_cast<float>(std::sin(s->phase[c]));
            s->phase[c] += s->step[c];
            if (s->phase[c] > 2 * M_PI)
                s->phase[c] -= 2 * M_PI;
        }
    if ((s->callbacks.fetch_add(1, std::memory_order_relaxed) & 63) == 0)
        s->sched.sample();
    s->lastCallbackNs.store(nowNs(), std::memory_order_relaxed);
    return 0;
}

std::string openStream(Stream& s, RtAudio::Api api, const Options& o)
{
    s.audio = makeAudio(api, &s.errors);
    // L'identifiant peut changer après un rebranchement : on retrouve le périphérique par son nom.
    std::optional<Device> d;
    for (const auto& x : devices(*s.audio))
        if (x.name == s.device.name && x.out > 0)
            d = x;
    if (!d)
        return "périphérique introuvable";
    s.device = *d;
    RtAudio::StreamParameters p;
    p.deviceId = d->id;
    p.nChannels = static_cast<unsigned>(s.channels);
    unsigned frames = o.period;
    RtAudio::StreamOptions opts;
    opts.streamName = "audio-probe-rtaudio";
    if (s.audio->openStream(&p, nullptr, RTAUDIO_FLOAT32, static_cast<unsigned>(o.rate), &frames, playCallback, &s,
                            &opts) != RTAUDIO_NO_ERROR)
        return std::string("ouverture refusée : ") + s.errors.last;
    if (s.audio->startStream() != RTAUDIO_NO_ERROR)
        return std::string("démarrage refusé : ") + s.errors.last;
    return {};
}

void closeStream(Stream& s)
{
    if (!s.audio)
        return;
    if (s.audio->isStreamRunning())
        s.audio->stopStream();
    if (s.audio->isStreamOpen())
        s.audio->closeStream();
    s.audio.reset();
}

// ---- P3 ----------------------------------------------------------------------------------

struct Capture {
    std::vector<float> samples;
    std::atomic<size_t> written{0};
    int channels = 8;
};

int recordCallback(void*, void* in, unsigned frames, double, RtAudioStreamStatus, void* user)
{
    auto* c = static_cast<Capture*>(user);
    const size_t n = static_cast<size_t>(frames) * static_cast<size_t>(c->channels);
    const size_t at = c->written.load(std::memory_order_relaxed);
    const size_t copy = std::min(n, c->samples.size() - at);
    std::memcpy(c->samples.data() + at, in, copy * sizeof(float));
    c->written.store(at + copy, std::memory_order_release);
    return 0;
}

int cmdMultichannel(const Options& o)
{
    const auto api = apiFromName(o.api);
    if (!api)
        return 2;
    ErrorLog log;
    auto probeAudio = makeAudio(*api, &log);
    const auto list = devices(*probeAudio);
    const auto play = select(list, o.play, true);
    const auto rec = select(list, o.record, false);
    if (!play || !rec)
        return 2;
    std::printf("Sortie : %s (%u canaux annoncés) ; entrée : %s (%u canaux annoncés)\n", play->name.c_str(), play->out,
                rec->name.c_str(), rec->in);

    Capture cap;
    cap.channels = o.channels;
    cap.samples.assign(static_cast<size_t>((o.seconds + 2) * o.rate) * static_cast<size_t>(o.channels), 0.0f);
    ErrorLog recErrors;
    auto recAudio = makeAudio(*api, &recErrors);
    RtAudio::StreamParameters rp;
    rp.deviceId = rec->id;
    rp.nChannels = static_cast<unsigned>(o.channels);
    unsigned frames = o.period;
    if (recAudio->openStream(nullptr, &rp, RTAUDIO_FLOAT32, static_cast<unsigned>(o.rate), &frames, recordCallback,
                             &cap) != RTAUDIO_NO_ERROR ||
        recAudio->startStream() != RTAUDIO_NO_ERROR) {
        std::fprintf(stderr, "Enregistrement impossible : %s\n", recErrors.last);
        return 1;
    }
    Stream s;
    s.device = *play;
    s.channels = o.channels;
    const auto freqs = channelFrequencies(o.channels);
    for (int c = 0; c < o.channels; ++c) {
        s.step[c] = 2 * M_PI * freqs[static_cast<size_t>(c)] / o.rate;
        s.gain[c] = 0.25f;
    }
    if (const std::string err = openStream(s, *api, o); !err.empty()) {
        std::fprintf(stderr, "Lecture impossible : %s\n", err.c_str());
        return 1;
    }
    const std::int64_t t0 = nowNs();
    while ((nowNs() - t0) < static_cast<std::int64_t>(o.seconds * 1e9))
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    closeStream(s);
    recAudio->stopStream();
    recAudio->closeStream();

    const size_t total = cap.written.load() / static_cast<size_t>(o.channels);
    const size_t first = std::min(total, static_cast<size_t>(o.rate));
    if (total - first < static_cast<size_t>(o.rate) / 2) {
        std::fprintf(stderr, "Enregistrement trop court (%zu trames).\n", total);
        return 1;
    }
    std::printf("\n===== Analyse de %zu trames (%d canaux) =====\n", total - first, o.channels);
    return printChannelResults(analyzeChannels(cap.samples, o.channels, first, total - first, o.rate)) ? 0 : 3;
}

// ---- P5 ----------------------------------------------------------------------------------

int cmdHotplug(const Options& o)
{
    const auto api = apiFromName(o.api);
    if (!api || o.devices.empty())
        return 2;
    ErrorLog watcherLog;
    auto watcher = makeAudio(*api, &watcherLog);
    const auto list = devices(*watcher);
    std::vector<std::unique_ptr<Stream>> streams;
    for (size_t k = 0; k < o.devices.size(); ++k) {
        const auto d = select(list, o.devices[k], true);
        if (!d)
            return 2;
        auto s = std::make_unique<Stream>();
        s->device = *d;
        s->channels = o.channels;
        // Plus de 2 canaux : une fréquence par canal (analysable comme en P3) ; sinon une hauteur
        // par périphérique.
        const auto freqs = channelFrequencies(o.channels);
        for (int c = 0; c < o.channels; ++c) {
            const double f = o.channels > 2 ? freqs[static_cast<size_t>(c)] : 440.0 + 220.0 * static_cast<double>(k);
            s->step[c] = 2 * M_PI * f / o.rate;
            s->gain[c] = o.channels > 2 ? 0.25f : 0.1f;
        }
        if (const std::string err = openStream(*s, *api, o); !err.empty()) {
            std::fprintf(stderr, "Ouverture de « %s » impossible : %s\n", d->name.c_str(), err.c_str());
            return 1;
        }
        std::printf("Ouvert : %s\n", s->device.name.c_str());
        streams.push_back(std::move(s));
    }
    const auto launch = [](Stream& s, const char* what, std::function<void()> job) {
        if (s.worker.joinable())
            s.worker.join();
        s.busyWhat = what;
        s.busyStartNs = nowNs();
        s.blockedReported = false;
        s.busy = true;
        s.worker = std::thread([&s, job = std::move(job)] {
            job();
            s.busy.store(false, std::memory_order_release);
        });
    };
    std::signal(SIGINT, onSignal);
    const std::int64_t t0 = nowNs();
    const auto at = [&](std::int64_t ns) { return ns ? (ns - t0) / 1e9 : -1.0; };
    while (!g_stop && (nowNs() - t0) < static_cast<std::int64_t>(o.seconds * 1e9)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        const std::int64_t now = nowNs();
        const auto listNow = devices(*watcher);
        for (auto& sp : streams) {
            Stream& s = *sp;
            if (!s.busy.load(std::memory_order_acquire) && s.worker.joinable()) {
                s.worker.join();
                if (s.busyWhat == "fermeture") {
                    s.closedNs = nowNs();
                    std::printf("[%6.1f s] %s : fermé\n", at(s.closedNs), s.device.name.c_str());
                } else {
                    std::printf("[%6.1f s] %s : %s\n", at(nowNs()), s.device.name.c_str(),
                                s.reopenError.empty() ? "rouvert" : ("réouverture impossible : " + s.reopenError).c_str());
                }
            }
            if (s.busy && !s.blockedReported && now - s.busyStartNs > 5'000'000'000LL) {
                s.blockedReported = true;
                std::printf("[%6.1f s] %s : BLOQUÉ dans %s depuis plus de 5 s\n", at(now), s.device.name.c_str(),
                            s.busyWhat.c_str());
            }
            const bool present = std::any_of(listNow.begin(), listNow.end(),
                                             [&](const Device& d) { return d.name == s.device.name && d.out > 0; });
            if (s.present && !present) {
                s.disappearedNs = now;
                s.callbacksAtDisappear = s.callbacks.load();
                std::printf("[%6.1f s] %s : DISPARU ; erreurs signalées par RtAudio : %llu%s%s ; fermeture…\n", at(now),
                            s.device.name.c_str(), static_cast<unsigned long long>(s.errors.count.load()),
                            s.errors.count ? " — " : "", s.errors.last);
                if (!s.busy)
                    launch(s, "fermeture", [&s] { closeStream(s); });
            } else if (!s.present && present) {
                s.reappearedNs = now;
                s.pendingReopen = true;
                std::printf("[%6.1f s] %s : RÉAPPARU\n", at(now), s.device.name.c_str());
            }
            s.present = present;
            if (s.pendingReopen && !s.busy) {
                s.pendingReopen = false;
                launch(s, "réouverture", [&s, &o, api] {
                    closeStream(s);
                    s.reopenError = openStream(s, *api, o);
                    if (s.reopenError.empty())
                        s.reopenedNs = nowNs();
                });
            }
        }
    }
    bool blocked = false;
    std::ostringstream json;
    json << "{\n  \"outil\": \"rtaudio\", \"version\": \"" << RtAudio::getVersion() << "\", \"api\": \"" << o.api
         << "\",\n  \"peripheriques\": [\n";
    std::printf("\n===== Résultats =====\n");
    for (size_t k = 0; k < streams.size(); ++k) {
        Stream& s = *streams[k];
        const bool b = s.busy.load();
        blocked = blocked || b;
        if (!b && s.worker.joinable())
            s.worker.join();
        std::printf("%s : ordonnancement du rappel : %s\n", s.device.name.c_str(), s.sched.text().c_str());
        std::printf("%s : callbacks %llu, sous-alimentations %llu, erreurs %llu (première à %.1f s)%s%s\n"
                    "  disparu %.1f s, fermé %.1f s, réapparu %.1f s, rouvert %.1f s%s\n",
                    s.device.name.c_str(), static_cast<unsigned long long>(s.callbacks.load()),
                    static_cast<unsigned long long>(s.underflows.load()),
                    static_cast<unsigned long long>(s.errors.count.load()), at(s.errors.firstNs), s.errors.count ? " — " : "",
                    s.errors.last, at(s.disappearedNs), at(s.closedNs), at(s.reappearedNs), at(b ? 0 : s.reopenedNs.load()),
                    b ? ("  — BLOQUÉ dans " + s.busyWhat).c_str() : "");
        json << (k ? ",\n" : "") << "    {\"nom\": \"" << jsonEscape(s.device.name) << "\", \"callbacks\": "
             << s.callbacks.load() << ", \"sous_alimentations\": " << s.underflows.load() << ", \"erreurs\": "
             << s.errors.count.load() << ", \"derniere_erreur\": \"" << jsonEscape(s.errors.last)
             << "\", \"disparu_s\": " << at(s.disappearedNs) << ", \"ferme_s\": " << at(s.closedNs)
             << ", \"reapparu_s\": " << at(s.reappearedNs) << ", \"rouvert_s\": " << at(b ? 0 : s.reopenedNs.load())
             << ", \"bloque_dans\": \"" << (b ? s.busyWhat : "") << "\"}";
    }
    json << "\n  ]\n}\n";
    if (!o.report.empty())
        std::ofstream(o.report) << json.str();
    std::fflush(stdout);
    if (blocked)
        std::_Exit(4);
    for (auto& s : streams)
        closeStream(*s);
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    const auto o = parse(argc, argv);
    if (!o) {
        std::fprintf(stderr, "Utilisation : voir l'en-tête de tools/audio-probe/rtaudio_probe.cpp\n");
        return 2;
    }
    if (o->command == "list")
        return cmdList(*o);
    if (o->command == "multichannel")
        return cmdMultichannel(*o);
    if (o->command == "hotplug")
        return cmdHotplug(*o);
    return 2;
}
