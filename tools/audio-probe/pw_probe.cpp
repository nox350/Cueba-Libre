// audio-probe-pipewire : mêmes mesures silencieuses que audio-probe (P1, P3, P5), avec l'API
// native de PipeWire (libpipewire 0.3), sans couche PulseAudio ni JACK.
//
//   audio-probe-pipewire list
//   audio-probe-pipewire multichannel --play NOEUD --record NOEUD [--channels 8] [--seconds 6]
//   audio-probe-pipewire hotplug --device NOEUD [--device NOEUD...] [--seconds 25] [--report F]
//
// NOEUD : partie du nom ou de la description d'un nœud PipeWire (« list » les affiche). Le
// rappel « process » tourne dans le thread de données de PipeWire : il n'alloue rien et ne prend
// aucun verrou.

#include "probe_common.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <spa/utils/dict.h>

#include <atomic>
#include <csignal>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <sched.h>
#include <unistd.h>
#include <sstream>
#include <cstdlib>
#include <thread>

namespace {

using namespace probe;

struct Options {
    std::string command;
    std::vector<std::string> devices;
    std::string play, record, report;
    int channels = 2;
    int rate = 48000;
    int period = 256;
    double seconds = 25;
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
        if (a == "--device") o.devices.push_back(v);
        else if (a == "--play") o.play = v;
        else if (a == "--record") o.record = v;
        else if (a == "--channels") o.channels = std::stoi(v);
        else if (a == "--rate") o.rate = std::stoi(v);
        else if (a == "--period") o.period = std::stoi(v);
        else if (a == "--seconds") o.seconds = std::stod(v);
        else if (a == "--report") o.report = v;
        else return std::nullopt;
    }
    return o;
}

// Positions des canaux, données explicitement (aucune carte implicite) : ordre 7.1 standard.
void positions(int channels, uint32_t* out)
{
    const uint32_t surround[8] = {SPA_AUDIO_CHANNEL_FL, SPA_AUDIO_CHANNEL_FR, SPA_AUDIO_CHANNEL_FC,
                                  SPA_AUDIO_CHANNEL_LFE, SPA_AUDIO_CHANNEL_RL, SPA_AUDIO_CHANNEL_RR,
                                  SPA_AUDIO_CHANNEL_SL, SPA_AUDIO_CHANNEL_SR};
    for (int c = 0; c < channels; ++c)
        out[c] = c < 8 ? surround[c] : SPA_AUDIO_CHANNEL_AUX0 + static_cast<uint32_t>(c - 8);
}

// ---- Connexion et registre (nœuds audio réels, avec notifications) -----------------------

struct Node {
    uint32_t id = 0;
    std::string name, description, mediaClass;
    bool present = true;
    std::int64_t addedNs = 0, removedNs = 0;
};

struct Pipewire {
    pw_thread_loop* loop = nullptr;
    pw_context* context = nullptr;
    pw_core* core = nullptr;
    pw_registry* registry = nullptr;
    spa_hook coreListener{}, registryListener{};
    std::map<uint32_t, Node> nodes; // protégé par le verrou de la boucle
    std::vector<std::string> events; // journal des apparitions / disparitions (même verrou)
    std::int64_t t0 = nowNs();
    int syncSeq = 0;
    bool synced = false;

    bool start()
    {
        loop = pw_thread_loop_new("audio-probe-pw", nullptr);
        if (!loop)
            return false;
        // Priorité temps réel du thread de données : la configuration client.conf de PipeWire
        // 1.0.5 ne charge pas module-rt ; client-rt.conf (fournie par PipeWire) le charge avant la
        // création des threads de données. Il passe par rtkit, puisque le compte n'a pas le droit
        // de SCHED_FIFO direct (ulimit -r = 0) ; sans succès, le thread reste en priorité normale.
        context = pw_context_new(pw_thread_loop_get_loop(loop),
                                 pw_properties_new(PW_KEY_CONFIG_NAME, "client-rt.conf", nullptr), 0);
        if (!context)
            return false;
        if (pw_thread_loop_start(loop) < 0)
            return false;
        pw_thread_loop_lock(loop);
        core = pw_context_connect(context, nullptr, 0);
        if (!core) {
            pw_thread_loop_unlock(loop);
            return false;
        }
        static const pw_core_events coreEvents = [] {
            pw_core_events e{};
            e.version = PW_VERSION_CORE_EVENTS;
            e.done = [](void* data, uint32_t id, int seq) {
                auto* pw = static_cast<Pipewire*>(data);
                if (id == PW_ID_CORE && seq == pw->syncSeq) {
                    pw->synced = true;
                    pw_thread_loop_signal(pw->loop, false);
                }
            };
            return e;
        }();
        pw_core_add_listener(core, &coreListener, &coreEvents, this);
        registry = pw_core_get_registry(core, PW_VERSION_REGISTRY, 0);
        static const pw_registry_events registryEvents = {
            .version = PW_VERSION_REGISTRY_EVENTS,
            .global =
                [](void* data, uint32_t id, uint32_t, const char* type, uint32_t, const spa_dict* props) {
                    auto* pw = static_cast<Pipewire*>(data);
                    if (std::strcmp(type, PW_TYPE_INTERFACE_Node) != 0 || !props)
                        return;
                    const char* cls = spa_dict_lookup(props, PW_KEY_MEDIA_CLASS);
                    if (!cls || std::strncmp(cls, "Audio/", 6) != 0)
                        return;
                    Node n;
                    n.id = id;
                    n.mediaClass = cls;
                    const char* name = spa_dict_lookup(props, PW_KEY_NODE_NAME);
                    const char* desc = spa_dict_lookup(props, PW_KEY_NODE_DESCRIPTION);
                    n.name = name ? name : "";
                    n.description = desc ? desc : n.name;
                    n.addedNs = nowNs();
                    pw->events.push_back("+ " + n.name);
                    pw->nodes[id] = n;
                },
            .global_remove =
                [](void* data, uint32_t id) {
                    auto* pw = static_cast<Pipewire*>(data);
                    auto it = pw->nodes.find(id);
                    if (it == pw->nodes.end())
                        return;
                    it->second.present = false;
                    it->second.removedNs = nowNs();
                    pw->events.push_back("- " + it->second.name);
                },
        };
        pw_registry_add_listener(registry, &registryListener, &registryEvents, this);
        // Aller-retour avec le serveur : tous les nœuds existants sont connus au retour.
        synced = false;
        syncSeq = pw_core_sync(core, PW_ID_CORE, 0);
        while (!synced)
            pw_thread_loop_wait(loop);
        pw_thread_loop_unlock(loop);
        return true;
    }

    // Nœud présent dont le nom ou la description contient sel.
    std::optional<Node> find(const std::string& sel, const char* classPrefix)
    {
        std::vector<Node> m;
        for (const auto& [id, n] : nodes)
            if (n.present && n.mediaClass.rfind(classPrefix, 0) == 0 &&
                (lower(n.name).find(lower(sel)) != std::string::npos ||
                 lower(n.description).find(lower(sel)) != std::string::npos))
                m.push_back(n);
        if (m.size() == 1)
            return m.front();
        std::fprintf(stderr, "« %s » : %zu nœuds %s correspondent\n", sel.c_str(), m.size(), classPrefix);
        return std::nullopt;
    }

    ~Pipewire()
    {
        if (loop)
            pw_thread_loop_stop(loop);
        if (registry)
            pw_proxy_destroy(reinterpret_cast<pw_proxy*>(registry));
        if (core)
            pw_core_disconnect(core);
        if (context)
            pw_context_destroy(context);
        if (loop)
            pw_thread_loop_destroy(loop);
    }
};

// ---- P1 ----------------------------------------------------------------------------------

int cmdList(Pipewire& pw)
{
    pw_thread_loop_lock(pw.loop);
    std::printf("libpipewire %s, serveur connecté (configuration client-rt.conf)\n", pw_get_library_version());
    for (const auto& [id, n] : pw.nodes)
        std::printf("  [%u] %-14s %-70.70s %s\n", id, n.mediaClass.c_str(), n.name.c_str(), n.description.c_str());
    pw_thread_loop_unlock(pw.loop);
    return 0;
}

// ---- Flux -------------------------------------------------------------------------------

struct Flow {
    Pipewire* pw = nullptr;
    std::string target; // node.name du nœud visé
    pw_stream* stream = nullptr;
    spa_hook listener{};
    bool capture = false;
    int channels = 2;
    double phase[32] = {}, step[32] = {};
    float gain[32] = {};
    std::vector<float>* recorded = nullptr; // capture : tampon préalloué
    std::atomic<size_t> written{0};
    std::atomic<std::uint64_t> callbacks{0};
    SchedSample sched;
    std::atomic<long> tid{0}; // thread du rappel (diagnostic)
    // États du flux (journal, protégé par le verrou de la boucle).
    std::vector<std::string> states;
    std::int64_t errorNs = 0, unconnectedNs = 0;
};

void onProcess(void* data)
{
    auto* f = static_cast<Flow*>(data);
    if ((f->callbacks.load(std::memory_order_relaxed) & 63) == 0)
        f->sched.sample();
    if (f->callbacks.load(std::memory_order_relaxed) == 0)
        f->tid.store(static_cast<long>(gettid()), std::memory_order_relaxed);
    pw_buffer* b = pw_stream_dequeue_buffer(f->stream);
    if (!b)
        return;
    spa_buffer* buf = b->buffer;
    auto* samples = static_cast<float*>(buf->datas[0].data);
    if (samples) {
        const uint32_t stride = sizeof(float) * static_cast<uint32_t>(f->channels);
        if (f->capture) {
            const uint32_t offset = std::min(buf->datas[0].chunk->offset, buf->datas[0].maxsize);
            const uint32_t size = std::min(buf->datas[0].chunk->size, buf->datas[0].maxsize - offset);
            const size_t n = size / sizeof(float);
            const size_t at = f->written.load(std::memory_order_relaxed);
            const size_t copy = std::min(n, f->recorded->size() - at);
            std::memcpy(f->recorded->data() + at, reinterpret_cast<uint8_t*>(samples) + offset, copy * sizeof(float));
            f->written.store(at + copy, std::memory_order_release);
        } else {
            uint32_t frames = buf->datas[0].maxsize / stride;
            if (b->requested)
                frames = std::min(frames, static_cast<uint32_t>(b->requested));
            for (uint32_t i = 0; i < frames; ++i)
                for (int c = 0; c < f->channels; ++c) {
                    samples[i * static_cast<uint32_t>(f->channels) + static_cast<uint32_t>(c)] =
                        f->gain[c] * static_cast<float>(std::sin(f->phase[c]));
                    f->phase[c] += f->step[c];
                    if (f->phase[c] > 2 * M_PI)
                        f->phase[c] -= 2 * M_PI;
                }
            buf->datas[0].chunk->offset = 0;
            buf->datas[0].chunk->stride = static_cast<int32_t>(stride);
            buf->datas[0].chunk->size = frames * stride;
        }
    }
    pw_stream_queue_buffer(f->stream, b);
    f->callbacks.fetch_add(1, std::memory_order_relaxed);
}

void onState(void* data, pw_stream_state, pw_stream_state state, const char* error)
{
    auto* f = static_cast<Flow*>(data);
    const double t = (nowNs() - f->pw->t0) / 1e9;
    char line[256];
    std::snprintf(line, sizeof line, "%.2f s %s%s%s", t, pw_stream_state_as_string(state), error ? " : " : "",
                  error ? error : "");
    f->states.push_back(line);
    if (state == PW_STREAM_STATE_ERROR && !f->errorNs)
        f->errorNs = nowNs();
    if (state == PW_STREAM_STATE_UNCONNECTED && !f->unconnectedNs)
        f->unconnectedNs = nowNs();
}

// À appeler avec le verrou de la boucle.
bool connectFlow(Flow& f, const Options& o)
{
    pw_properties* props = pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY,
                                             f.capture ? "Capture" : "Playback", PW_KEY_MEDIA_ROLE, "Production",
                                             PW_KEY_TARGET_OBJECT, f.target.c_str(), PW_KEY_NODE_DONT_RECONNECT, "true",
                                             nullptr);
    if (f.capture)
        pw_properties_set(props, PW_KEY_STREAM_CAPTURE_SINK, "true");
    pw_properties_setf(props, PW_KEY_NODE_LATENCY, "%d/%d", o.period, o.rate);
    f.stream = pw_stream_new(f.pw->core, f.capture ? "audio-probe-pw (enregistrement)" : "audio-probe-pw", props);
    if (!f.stream)
        return false;
    static const pw_stream_events events = [] {
        pw_stream_events e{};
        e.version = PW_VERSION_STREAM_EVENTS;
        e.state_changed = onState;
        e.process = onProcess;
        return e;
    }();
    pw_stream_add_listener(f.stream, &f.listener, &events, &f);
    uint8_t buffer[1024];
    spa_pod_builder builder;
    spa_pod_builder_init(&builder, buffer, sizeof buffer);
    spa_audio_info_raw info{};
    info.format = SPA_AUDIO_FORMAT_F32;
    info.rate = static_cast<uint32_t>(o.rate);
    info.channels = static_cast<uint32_t>(f.channels);
    positions(f.channels, info.position);
    const spa_pod* params[1] = {spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &info)};
    const auto flags = static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS |
                                                    PW_STREAM_FLAG_RT_PROCESS);
    return pw_stream_connect(f.stream, f.capture ? PW_DIRECTION_INPUT : PW_DIRECTION_OUTPUT, PW_ID_ANY, flags, params, 1) ==
           0;
}

void destroyFlow(Flow& f)
{
    if (f.stream) {
        pw_stream_destroy(f.stream);
        f.stream = nullptr;
    }
}

std::string policyText(const Flow& f) { return f.sched.text(); }

// ---- P3 ----------------------------------------------------------------------------------

int cmdMultichannel(Pipewire& pw, const Options& o)
{
    pw_thread_loop_lock(pw.loop);
    const auto play = pw.find(o.play, "Audio/Sink");
    const auto rec = pw.find(o.record, "Audio/Sink");
    pw_thread_loop_unlock(pw.loop);
    if (!play || !rec)
        return 2;
    std::vector<float> recorded(static_cast<size_t>((o.seconds + 2) * o.rate) * static_cast<size_t>(o.channels));
    Flow out, in;
    out.pw = in.pw = &pw;
    out.target = play->name;
    in.target = rec->name;
    out.channels = in.channels = o.channels;
    in.capture = true;
    in.recorded = &recorded;
    const auto freqs = channelFrequencies(o.channels);
    for (int c = 0; c < o.channels; ++c) {
        out.step[c] = 2 * M_PI * freqs[static_cast<size_t>(c)] / o.rate;
        out.gain[c] = 0.25f;
    }
    pw_thread_loop_lock(pw.loop);
    const bool ok = connectFlow(in, o) && connectFlow(out, o);
    pw_thread_loop_unlock(pw.loop);
    if (!ok) {
        std::fprintf(stderr, "Connexion des flux impossible.\n");
        return 1;
    }
    std::printf("Lecture vers %s, enregistrement de sa sortie (%d canaux, positions FL FR FC LFE RL RR SL SR)\n",
                play->name.c_str(), o.channels);
    std::this_thread::sleep_for(std::chrono::milliseconds(static_cast<int>(o.seconds * 1000)));
    pw_thread_loop_lock(pw.loop);
    destroyFlow(out);
    destroyFlow(in);
    pw_thread_loop_unlock(pw.loop);
    std::printf("Ordonnancement du rappel de lecture : %s\n", policyText(out).c_str());
    const size_t total = in.written.load() / static_cast<size_t>(o.channels);
    const size_t first = std::min(total, static_cast<size_t>(o.rate));
    if (total - first < static_cast<size_t>(o.rate) / 2) {
        std::fprintf(stderr, "Enregistrement trop court (%zu trames).\n", total);
        return 1;
    }
    std::printf("\n===== Analyse de %zu trames (%d canaux) =====\n", total - first, o.channels);
    return printChannelResults(analyzeChannels(recorded, o.channels, first, total - first, o.rate)) ? 0 : 3;
}

// ---- P5 ----------------------------------------------------------------------------------

int cmdHotplug(Pipewire& pw, const Options& o)
{
    std::vector<std::unique_ptr<Flow>> flows;
    pw_thread_loop_lock(pw.loop);
    for (size_t k = 0; k < o.devices.size(); ++k) {
        const auto n = pw.find(o.devices[k], "Audio/Sink");
        if (!n) {
            pw_thread_loop_unlock(pw.loop);
            return 2;
        }
        auto f = std::make_unique<Flow>();
        f->pw = &pw;
        f->target = n->name;
        f->channels = o.channels;
        for (int c = 0; c < o.channels; ++c) {
            f->step[c] = 2 * M_PI * (440.0 + 220.0 * static_cast<double>(k)) / o.rate;
            f->gain[c] = 0.1f;
        }
        if (!connectFlow(*f, o)) {
            pw_thread_loop_unlock(pw.loop);
            return 1;
        }
        std::printf("Ouvert : %s\n", n->name.c_str());
        flows.push_back(std::move(f));
    }
    pw.events.clear();
    pw_thread_loop_unlock(pw.loop);

    // K21 : demande de priorité temps réel faite par l'application elle-même, à rtkit, pour le
    // thread de données (le module-rt de PipeWire 1.0.5 ne la rend pas effective pour un client).
    for (int i = 0; i < 100 && flows.front()->tid.load() == 0; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (const long tid = flows.front()->tid.load()) {
        const std::string cmd = "busctl call --system org.freedesktop.RealtimeKit1 /org/freedesktop/RealtimeKit1 "
                                "org.freedesktop.RealtimeKit1 MakeThreadRealtimeWithPID ttu " +
                                std::to_string(getpid()) + " " + std::to_string(tid) + " 20";
        std::printf("Demande rtkit pour le thread %ld : %s\n", tid, std::system(cmd.c_str()) == 0 ? "acceptée" : "refusée");
    }

    std::map<std::string, std::int64_t> removed, added, reopened;
    std::map<std::string, std::uint64_t> callbacksAtRemoval;
    const auto at = [&](std::int64_t ns) { return ns ? (ns - pw.t0) / 1e9 : -1.0; };
    const std::int64_t end = nowNs() + static_cast<std::int64_t>(o.seconds * 1e9);
    while (nowNs() < end) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        pw_thread_loop_lock(pw.loop);
        // Notifications du registre : disparition puis réapparition d'un nœud visé.
        for (const std::string& e : pw.events) {
            const std::string name = e.substr(2);
            for (auto& f : flows) {
                if (f->target != name)
                    continue;
                if (e[0] == '-') {
                    removed[name] = nowNs();
                    callbacksAtRemoval[name] = f->callbacks.load();
                    std::printf("[%6.2f s] %s : DISPARU (notification du registre)\n", at(removed[name]), name.c_str());
                } else {
                    added[name] = nowNs();
                    std::printf("[%6.2f s] %s : RÉAPPARU (notification du registre) ; réouverture\n", at(added[name]),
                                name.c_str());
                    const std::int64_t t = nowNs();
                    destroyFlow(*f);
                    f->callbacks = 0;
                    if (connectFlow(*f, o)) {
                        reopened[name] = nowNs();
                        std::printf("[%6.2f s] %s : rouvert (%.1f ms)\n", at(reopened[name]), name.c_str(),
                                    (reopened[name] - t) / 1e6);
                    }
                }
            }
        }
        pw.events.clear();
        pw_thread_loop_unlock(pw.loop);
    }
    pw_thread_loop_lock(pw.loop);
    std::ostringstream json;
    json << "{\n  \"outil\": \"pipewire\", \"version\": \"" << pw_get_library_version() << "\",\n  \"flux\": [\n";
    std::printf("\n===== Résultats =====\n");
    for (size_t k = 0; k < flows.size(); ++k) {
        Flow& f = *flows[k];
        std::printf("%s : rappels %llu ; ordonnancement %s (thread %ld)\n  états :", f.target.c_str(),
                    static_cast<unsigned long long>(f.callbacks.load()), policyText(f).c_str(), f.tid.load());
        for (const auto& s : f.states)
            std::printf(" [%s]", s.c_str());
        std::printf("\n  disparu %.2f s, réapparu %.2f s, rouvert %.2f s\n", at(removed[f.target]), at(added[f.target]),
                    at(reopened[f.target]));
        json << (k ? ",\n" : "") << "    {\"noeud\": \"" << jsonEscape(f.target) << "\", \"rappels\": " << f.callbacks.load()
             << ", \"ordonnancement\": \"" << jsonEscape(policyText(f)) << "\", \"disparu_s\": " << at(removed[f.target])
             << ", \"reapparu_s\": " << at(added[f.target]) << ", \"rouvert_s\": " << at(reopened[f.target]) << "}";
        destroyFlow(f);
    }
    pw_thread_loop_unlock(pw.loop);
    json << "\n  ]\n}\n";
    if (!o.report.empty())
        std::ofstream(o.report) << json.str();
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    const auto o = parse(argc, argv);
    if (!o) {
        std::fprintf(stderr, "Utilisation : voir l'en-tête de tools/audio-probe/pw_probe.cpp\n");
        return 2;
    }
    pw_init(&argc, &argv);
    int code = 2;
    {
        Pipewire pw;
        if (!pw.start()) {
            std::fprintf(stderr, "Connexion à PipeWire impossible.\n");
            return 1;
        }
        if (o->command == "list")
            code = cmdList(pw);
        else if (o->command == "multichannel")
            code = cmdMultichannel(pw, *o);
        else if (o->command == "hotplug")
            code = cmdHotplug(pw, *o);
    }
    pw_deinit();
    return code;
}
