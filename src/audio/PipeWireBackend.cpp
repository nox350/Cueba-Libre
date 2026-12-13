#include "PipeWireBackend.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <spa/param/audio/raw-types.h>
#include <spa/utils/dict.h>
#include <spa/utils/keys.h>

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QRegularExpression>
#include <QStringList>

#include <atomic>
#include <chrono>
#include <cstring>
#include <algorithm>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>

namespace cueba::audio {

namespace {

std::int64_t nowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

constexpr std::uint32_t kMaxFrames = 8192; // = Mixer::Config::maxFramesPerRender

// « FL » → SPA_AUDIO_CHANNEL_FL (table de types de SPA : « Spa:Enum:AudioChannel:FL ») ; inconnu : vide.
std::optional<std::uint32_t> channelFromShortName(const QString& name)
{
    for (const spa_type_info* t = spa_type_audio_channel; t->name; ++t) {
        const QString full = QString::fromLatin1(t->name);
        if (full.section(QLatin1Char(':'), -1) == name)
            return t->type;
    }
    return std::nullopt;
}

// « [ FL FR ] » ou « FL,FR » → {FL, FR}.
QStringList parsePositions(const char* text)
{
    QStringList names;
    if (!text)
        return names;
    for (const QString& t : QString::fromUtf8(text).split(QRegularExpression(QStringLiteral("[\\[\\], ]+")), Qt::SkipEmptyParts))
        names << t;
    return names;
}

struct Node {
    std::uint32_t id = 0;
    std::uint32_t deviceId = 0; // carte PipeWire du nœud (« device.id ») ; 0 : inconnue
    AudioDeviceInfo info;
    // Proxy lié au nœud : ses informations complètes (canaux, positions, fréquence) ne sont pas
    // dans l'annonce du registre.
    pw_proxy* proxy = nullptr;
    spa_hook listener{};
};

// Canaux, positions et fréquence d'une sortie, d'après les propriétés de son nœud.
void readAudioProps(const spa_dict* props, AudioDeviceInfo& info)
{
    if (!props)
        return;
    if (const char* pos = spa_dict_lookup(props, SPA_KEY_AUDIO_POSITION)) {
        info.channelNames.clear();
        for (const QString& p : parsePositions(pos))
            info.channelNames.push_back(p);
    }
    if (const char* ch = spa_dict_lookup(props, SPA_KEY_AUDIO_CHANNELS))
        info.maxOutputChannels = std::atoi(ch);
    if (info.maxOutputChannels == 0)
        info.maxOutputChannels = static_cast<int>(info.channelNames.size());
    if (const char* rate = spa_dict_lookup(props, SPA_KEY_AUDIO_RATE))
        info.sampleRates = {std::atoi(rate)};
}

} // namespace

struct PipeWireBackend::Impl {
    struct Stream {
        Impl* owner = nullptr;
        int handle = 0;
        OutputConfig config;
        QString description; // nom lisible de la sortie (« Razer BlackShark V2 X USB Stéréo analogique »)
        IRenderer* renderer = nullptr;
        pw_stream* stream = nullptr;
        spa_hook listener{};
        std::atomic<long> tid{0};
        // États : écrits dans la boucle PipeWire, lus sous son verrou.
        StreamState state = StreamState::Starting;
        QString error;
        QString detail;
        std::int64_t changedNs = 0;
        bool realtimeRequested = false;
        QString scheduling;
        std::atomic<std::int64_t> latencyUs{-1}; // écrit par le rappel de données (−1 : inconnu)
    };

    pw_thread_loop* loop = nullptr;
    pw_context* context = nullptr;
    pw_core* core = nullptr;
    pw_registry* registry = nullptr;
    spa_hook coreListener{}, registryListener{};
    std::map<std::uint32_t, QString> cards; // cartes PipeWire : identifiant → « device.name » (K31)
    std::map<std::uint32_t, std::unique_ptr<Node>> nodes; // sorties audio présentes (verrou de la boucle)
    std::vector<DeviceEvent> events;              // verrou de la boucle
    std::map<int, std::unique_ptr<Stream>> streams;
    int nextHandle = 1;
    int syncSeq = 0;
    bool synced = false;

    static void onProcess(void* data)
    {
        auto* s = static_cast<Stream*>(data);
        if (s->tid.load(std::memory_order_relaxed) == 0)
            s->tid.store(static_cast<long>(gettid()), std::memory_order_relaxed);
        pw_buffer* b = pw_stream_dequeue_buffer(s->stream);
        if (!b)
            return;
        spa_data& d0 = b->buffer->datas[0];
        auto* out = static_cast<float*>(d0.data);
        if (out) {
            const auto stride = static_cast<std::uint32_t>(sizeof(float) * static_cast<size_t>(s->config.channels));
            std::uint32_t frames = d0.maxsize / stride;
            if (b->requested)
                frames = std::min(frames, static_cast<std::uint32_t>(b->requested));
            frames = std::min(frames, kMaxFrames);
            // Retard annoncé par PipeWire pour ce que l'on écrit maintenant : chemin jusqu'à la
            // carte, plus ce qui attend déjà dans le flux et dans son rééchantillonneur.
            pw_time t{};
            if (pw_stream_get_time_n(s->stream, &t, sizeof t) == 0 && t.rate.denom > 0 && s->config.sampleRate > 0) {
                const double delayUs = double(t.delay) * 1e6 * double(t.rate.num) / double(t.rate.denom);
                const double queuedUs = (double(t.queued) / double(stride) + double(t.buffered)) * 1e6 / s->config.sampleRate;
                s->latencyUs.store(static_cast<std::int64_t>(delayUs + queuedUs), std::memory_order_relaxed);
            }
            s->renderer->render(out, frames);
            d0.chunk->offset = 0;
            d0.chunk->stride = static_cast<int32_t>(stride);
            d0.chunk->size = frames * stride;
        }
        pw_stream_queue_buffer(s->stream, b);
    }

    static void onState(void* data, pw_stream_state, pw_stream_state state, const char* error)
    {
        auto* s = static_cast<Stream*>(data);
        if (state == PW_STREAM_STATE_STREAMING) {
            s->state = StreamState::Running;
            s->changedNs = nowNs();
        } else if (state == PW_STREAM_STATE_ERROR || state == PW_STREAM_STATE_UNCONNECTED) {
            if (s->state != StreamState::Lost && s->state != StreamState::Error) {
                s->state = s->state == StreamState::Running ? StreamState::Lost : StreamState::Error;
                // Message en français, avec le nom lisible ; le texte brut de PipeWire (anglais,
                // « target not found »…) n'est gardé que comme détail technique pour le journal.
                s->error = s->state == StreamState::Lost
                               ? QStringLiteral("Sortie « %1 » perdue (débranchée ou retirée).").arg(s->description)
                               : QStringLiteral("Ouverture de la sortie « %1 » impossible.").arg(s->description);
                s->detail = QStringLiteral("PipeWire, nœud %1 : %2")
                                .arg(s->config.deviceId, error ? QString::fromUtf8(error) : QStringLiteral("(aucun détail)"));
                s->changedNs = nowNs();
            }
        }
    }

    static void onGlobal(void* data, uint32_t id, uint32_t, const char* type, uint32_t, const spa_dict* props)
    {
        auto* d = static_cast<Impl*>(data);
        if (props && std::strcmp(type, PW_TYPE_INTERFACE_Device) == 0) {
            // Cartes : leur nom stable, pour reconnaître une sortie dont le port ou le profil a
            // changé (K31). Elles peuvent être annoncées avant ou après leurs nœuds.
            if (const char* name = spa_dict_lookup(props, PW_KEY_DEVICE_NAME))
                d->cards[id] = QString::fromUtf8(name);
            return;
        }
        if (std::strcmp(type, PW_TYPE_INTERFACE_Node) != 0 || !props)
            return;
        const char* cls = spa_dict_lookup(props, PW_KEY_MEDIA_CLASS);
        if (!cls || std::strcmp(cls, "Audio/Sink") != 0)
            return;
        auto n = std::make_unique<Node>();
        n->id = id;
        const char* name = spa_dict_lookup(props, PW_KEY_NODE_NAME);
        const char* desc = spa_dict_lookup(props, PW_KEY_NODE_DESCRIPTION);
        n->info.persistentId = QString::fromUtf8(name ? name : "");
        n->info.name = QString::fromUtf8(desc ? desc : (name ? name : ""));
        n->info.backend = QStringLiteral("pipewire");
        n->info.connected = true;
        if (const char* dev = spa_dict_lookup(props, PW_KEY_DEVICE_ID))
            n->deviceId = static_cast<std::uint32_t>(std::strtoul(dev, nullptr, 10));
        readAudioProps(props, n->info);
        n->proxy = static_cast<pw_proxy*>(pw_registry_bind(d->registry, id, PW_TYPE_INTERFACE_Node, PW_VERSION_NODE, 0));
        if (n->proxy) {
            static const pw_node_events nodeEvents = [] {
                pw_node_events e{};
                e.version = PW_VERSION_NODE_EVENTS;
                e.info = [](void* data, const pw_node_info* info) {
                    if (info && (info->change_mask & PW_NODE_CHANGE_MASK_PROPS))
                        readAudioProps(info->props, static_cast<Node*>(data)->info);
                };
                return e;
            }();
            pw_proxy_add_object_listener(n->proxy, &n->listener, &nodeEvents, n.get());
        }
        d->events.push_back({DeviceEvent::Type::Added, n->info.persistentId, nowNs()});
        d->nodes[id] = std::move(n);
    }

    static void onGlobalRemove(void* data, uint32_t id)
    {
        auto* d = static_cast<Impl*>(data);
        d->cards.erase(id);
        const auto it = d->nodes.find(id);
        if (it == d->nodes.end())
            return;
        d->events.push_back({DeviceEvent::Type::Removed, it->second->info.persistentId, nowNs()});
        if (it->second->proxy)
            pw_proxy_destroy(it->second->proxy);
        d->nodes.erase(it);
    }
};

PipeWireBackend::PipeWireBackend() : d(std::make_unique<Impl>()) {}

Result<std::unique_ptr<PipeWireBackend>> PipeWireBackend::create()
{
    pw_init(nullptr, nullptr);
    std::unique_ptr<PipeWireBackend> b(new PipeWireBackend());
    Impl& d = *b->d;
    d.loop = pw_thread_loop_new("cueba-pipewire", nullptr);
    if (d.loop)
        d.context = pw_context_new(pw_thread_loop_get_loop(d.loop), nullptr, 0);
    if (!d.loop || !d.context || pw_thread_loop_start(d.loop) < 0)
        return Error{ErrorCode::IoError, QStringLiteral("PipeWire : initialisation impossible.")};
    pw_thread_loop_lock(d.loop);
    d.core = pw_context_connect(d.context, nullptr, 0);
    if (!d.core) {
        pw_thread_loop_unlock(d.loop);
        return Error{ErrorCode::IoError,
                     QStringLiteral("PipeWire injoignable : le serveur de son n'est pas lancé. Cueba - Libre a besoin de "
                                    "PipeWire sous Linux.")};
    }
    static const pw_core_events coreEvents = [] {
        pw_core_events e{};
        e.version = PW_VERSION_CORE_EVENTS;
        e.done = [](void* data, uint32_t id, int seq) {
            auto* impl = static_cast<Impl*>(data);
            if (id == PW_ID_CORE && seq == impl->syncSeq) {
                impl->synced = true;
                pw_thread_loop_signal(impl->loop, false);
            }
        };
        return e;
    }();
    pw_core_add_listener(d.core, &d.coreListener, &coreEvents, &d);
    d.registry = pw_core_get_registry(d.core, PW_VERSION_REGISTRY, 0);
    static const pw_registry_events registryEvents = [] {
        pw_registry_events e{};
        e.version = PW_VERSION_REGISTRY_EVENTS;
        e.global = Impl::onGlobal;
        e.global_remove = Impl::onGlobalRemove;
        return e;
    }();
    pw_registry_add_listener(d.registry, &d.registryListener, &registryEvents, &d);
    d.synced = false;
    d.syncSeq = pw_core_sync(d.core, PW_ID_CORE, 0);
    while (!d.synced)
        pw_thread_loop_wait(d.loop);
    // Second aller-retour : les informations des nœuds liés pendant le premier sont arrivées.
    d.synced = false;
    d.syncSeq = pw_core_sync(d.core, PW_ID_CORE, 0);
    while (!d.synced)
        pw_thread_loop_wait(d.loop);
    d.events.clear(); // les sorties présentes au départ ne sont pas des « apparitions »
    pw_thread_loop_unlock(d.loop);
    return b;
}

PipeWireBackend::~PipeWireBackend()
{
    if (!d->loop)
        return;
    pw_thread_loop_lock(d->loop);
    for (auto& [h, s] : d->streams)
        if (s->stream)
            pw_stream_destroy(s->stream);
    d->streams.clear();
    for (auto& [id, n] : d->nodes)
        if (n->proxy)
            pw_proxy_destroy(n->proxy);
    d->nodes.clear();
    if (d->registry)
        pw_proxy_destroy(reinterpret_cast<pw_proxy*>(d->registry));
    if (d->core)
        pw_core_disconnect(d->core);
    pw_thread_loop_unlock(d->loop);
    pw_thread_loop_stop(d->loop);
    if (d->context)
        pw_context_destroy(d->context);
    pw_thread_loop_destroy(d->loop);
}

std::vector<AudioDeviceInfo> PipeWireBackend::devices()
{
    std::vector<AudioDeviceInfo> list;
    pw_thread_loop_lock(d->loop);
    for (const auto& [id, n] : d->nodes) {
        list.push_back(n->info);
        if (const auto card = d->cards.find(n->deviceId); n->deviceId && card != d->cards.end())
            list.back().card = card->second;
    }
    pw_thread_loop_unlock(d->loop);
    return list;
}

std::vector<std::uint32_t> streamChannelPositions(const std::vector<QString>& devicePositions, int channels)
{
    const int count = std::clamp(channels, 0, static_cast<int>(SPA_AUDIO_MAX_CHANNELS));
    std::vector<std::uint32_t> out;
    if (devicePositions.empty()) { // le périphérique ne donne rien : disposition d'avant (mono, 7.1, puis AUX)
        const std::uint32_t surround[8] = {SPA_AUDIO_CHANNEL_FL, SPA_AUDIO_CHANNEL_FR, SPA_AUDIO_CHANNEL_FC,
                                           SPA_AUDIO_CHANNEL_LFE, SPA_AUDIO_CHANNEL_RL, SPA_AUDIO_CHANNEL_RR,
                                           SPA_AUDIO_CHANNEL_SL, SPA_AUDIO_CHANNEL_SR};
        for (int c = 0; c < count; ++c)
            out.push_back(count == 1 ? std::uint32_t(SPA_AUDIO_CHANNEL_MONO) : c < 8 ? surround[c] : std::uint32_t(SPA_AUDIO_CHANNEL_AUX0) + std::uint32_t(c - 8));
        return out;
    }
    std::set<std::uint32_t> used;
    for (int c = 0; c < count; ++c) {
        std::optional<std::uint32_t> p;
        if (c < static_cast<int>(devicePositions.size()))
            p = channelFromShortName(devicePositions[static_cast<size_t>(c)]);
        if (!p || used.count(*p))
            p = SPA_AUDIO_CHANNEL_AUX0 + static_cast<std::uint32_t>(c);
        while (used.count(*p)) // AUXn déjà pris par le périphérique : suivant libre
            ++*p;
        used.insert(*p);
        out.push_back(*p);
    }
    return out;
}

Result<int> PipeWireBackend::openOutput(const OutputConfig& config, IRenderer* renderer)
{
    if (config.channels < 1 || config.channels > static_cast<int>(SPA_AUDIO_MAX_CHANNELS) || !renderer)
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Configuration de sortie invalide.")};
    auto s = std::make_unique<Impl::Stream>();
    s->owner = d.get();
    s->config = config;
    s->renderer = renderer;
    pw_thread_loop_lock(d->loop);
    bool present = false;
    for (const auto& [id, n] : d->nodes)
        if (n->info.persistentId == config.deviceId) {
            present = true;
            s->description = n->info.name;
        }
    if (!present) {
        pw_thread_loop_unlock(d->loop);
        return Error{ErrorCode::NotFound, QStringLiteral("Sortie « %1 » absente.").arg(config.deviceId)};
    }
    const QByteArray target = config.deviceId.toUtf8();
    pw_properties* props =
        pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Playback", PW_KEY_MEDIA_ROLE, "Production",
                          PW_KEY_APP_NAME, "Cueba - Libre", PW_KEY_TARGET_OBJECT, target.constData(),
                          // Jamais déplacée vers une autre sortie si la sienne disparaît.
                          PW_KEY_NODE_DONT_RECONNECT, "true", nullptr);
    pw_properties_setf(props, PW_KEY_NODE_LATENCY, "%d/%d", config.periodFrames, config.sampleRate);
    s->stream = pw_stream_new(d->core, "Cueba - Libre", props);
    if (!s->stream) {
        pw_thread_loop_unlock(d->loop);
        return Error{ErrorCode::IoError, QStringLiteral("PipeWire : création du flux impossible.")};
    }
    static const pw_stream_events events = [] {
        pw_stream_events e{};
        e.version = PW_VERSION_STREAM_EVENTS;
        e.state_changed = Impl::onState;
        e.process = Impl::onProcess;
        return e;
    }();
    pw_stream_add_listener(s->stream, &s->listener, &events, s.get());
    uint8_t buffer[1024];
    spa_pod_builder builder;
    spa_pod_builder_init(&builder, buffer, sizeof buffer);
    spa_audio_info_raw info{};
    info.format = SPA_AUDIO_FORMAT_F32;
    info.rate = static_cast<uint32_t>(config.sampleRate);
    info.channels = static_cast<uint32_t>(config.channels);
    std::vector<QString> devicePositions;
    for (const auto& [id, n] : d->nodes)
        if (n->info.persistentId == config.deviceId)
            devicePositions = n->info.channelNames;
    const std::vector<std::uint32_t> pos = streamChannelPositions(devicePositions, config.channels);
    std::copy(pos.begin(), pos.end(), info.position);
    const spa_pod* params[1] = {spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &info)};
    const auto flags = static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS |
                                                    PW_STREAM_FLAG_RT_PROCESS);
    if (pw_stream_connect(s->stream, PW_DIRECTION_OUTPUT, PW_ID_ANY, flags, params, 1) < 0) {
        pw_stream_destroy(s->stream);
        pw_thread_loop_unlock(d->loop);
        return Error{ErrorCode::IoError, QStringLiteral("PipeWire : connexion du flux impossible.")};
    }
    const int handle = d->nextHandle++;
    s->handle = handle;
    s->changedNs = nowNs();
    d->streams[handle] = std::move(s);
    pw_thread_loop_unlock(d->loop);
    return handle;
}

void PipeWireBackend::closeOutput(int handle)
{
    pw_thread_loop_lock(d->loop);
    if (auto it = d->streams.find(handle); it != d->streams.end()) {
        if (it->second->stream)
            pw_stream_destroy(it->second->stream);
        d->streams.erase(it);
    }
    pw_thread_loop_unlock(d->loop);
}

std::optional<std::chrono::microseconds> PipeWireBackend::outputLatency(int handle)
{
    pw_thread_loop_lock(d->loop);
    const auto it = d->streams.find(handle);
    const std::int64_t us = it == d->streams.end() ? -1 : it->second->latencyUs.load(std::memory_order_relaxed);
    pw_thread_loop_unlock(d->loop);
    if (us < 0)
        return std::nullopt;
    return std::chrono::microseconds(us);
}

StreamStatus PipeWireBackend::status(int handle)
{
    StreamStatus st;
    long tid = 0;
    bool ask = false;
    pw_thread_loop_lock(d->loop);
    const auto it = d->streams.find(handle);
    if (it == d->streams.end()) {
        pw_thread_loop_unlock(d->loop);
        st.state = StreamState::Error;
        st.error = QStringLiteral("Flux inconnu.");
        return st;
    }
    Impl::Stream& s = *it->second;
    tid = s.tid.load();
    ask = tid != 0 && !s.realtimeRequested;
    if (ask)
        s.realtimeRequested = true;
    pw_thread_loop_unlock(d->loop);
    // Hors du verrou : appel D-Bus bloquant.
    QString rtError;
    if (ask)
        if (auto r = requestRealtime(tid); !r.ok())
            rtError = r.error().message;
    pw_thread_loop_lock(d->loop);
    if (auto again = d->streams.find(handle); again != d->streams.end()) {
        Impl::Stream& s2 = *again->second;
        if (tid)
            s2.scheduling = schedulingOf(tid) + (rtError.isEmpty() ? QString() : QStringLiteral(" (") + rtError + QLatin1Char(')'));
        st.state = s2.state;
        st.error = s2.error;
        st.detail = s2.detail;
        st.changedNs = s2.changedNs;
        st.dataThread = tid;
        st.scheduling = s2.scheduling;
    }
    pw_thread_loop_unlock(d->loop);
    return st;
}

std::vector<DeviceEvent> PipeWireBackend::takeDeviceEvents()
{
    pw_thread_loop_lock(d->loop);
    std::vector<DeviceEvent> out = std::move(d->events);
    d->events.clear();
    pw_thread_loop_unlock(d->loop);
    return out;
}

Result<void> requestRealtime(long threadId)
{
    QDBusInterface rtkit(QStringLiteral("org.freedesktop.RealtimeKit1"), QStringLiteral("/org/freedesktop/RealtimeKit1"),
                         QStringLiteral("org.freedesktop.RealtimeKit1"), QDBusConnection::systemBus());
    if (!rtkit.isValid())
        return Error{ErrorCode::IoError, QStringLiteral("rtkit indisponible")};
    const qlonglong maxTime = rtkit.property("RTTimeUSecMax").toLongLong();
    const int maxPriority = rtkit.property("MaxRealtimePriority").toInt();
    if (maxTime <= 0 || maxPriority <= 0)
        return Error{ErrorCode::IoError, QStringLiteral("rtkit : limites illisibles")};
    // rtkit exige une limite de temps CPU temps réel (RLIMIT_RTTIME) au plus égale à la sienne.
    rlimit rl{};
    getrlimit(RLIMIT_RTTIME, &rl);
    if (rl.rlim_max == RLIM_INFINITY || rl.rlim_max > static_cast<rlim_t>(maxTime)) {
        rl.rlim_cur = rl.rlim_max = static_cast<rlim_t>(maxTime);
        if (setrlimit(RLIMIT_RTTIME, &rl) != 0)
            return Error{ErrorCode::IoError, QStringLiteral("RLIMIT_RTTIME non réglable")};
    }
    const QDBusMessage reply = rtkit.call(QStringLiteral("MakeThreadRealtimeWithPID"),
                                          QVariant::fromValue<quint64>(static_cast<quint64>(getpid())),
                                          QVariant::fromValue<quint64>(static_cast<quint64>(threadId)),
                                          QVariant::fromValue<quint32>(static_cast<quint32>(maxPriority)));
    if (reply.type() == QDBusMessage::ErrorMessage)
        return Error{ErrorCode::IoError, QStringLiteral("rtkit a refusé : %1").arg(reply.errorMessage())};
    return {};
}

QString schedulingOf(long threadId)
{
    int policy = sched_getscheduler(static_cast<pid_t>(threadId));
    sched_param p{};
    if (policy < 0 || sched_getparam(static_cast<pid_t>(threadId), &p) != 0)
        return QStringLiteral("inconnu");
#ifdef SCHED_RESET_ON_FORK
    policy &= ~SCHED_RESET_ON_FORK;
#endif
    if (policy == SCHED_RR)
        return QStringLiteral("SCHED_RR %1").arg(p.sched_priority);
    if (policy == SCHED_FIFO)
        return QStringLiteral("SCHED_FIFO %1").arg(p.sched_priority);
    return QStringLiteral("SCHED_OTHER (normal)");
}

} // namespace cueba::audio
