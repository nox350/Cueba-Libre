#include "audio/MiniaudioBackend.h"

#include "audio/miniaudio/MaConfig.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#include <audioclient.h>
#elif defined(__APPLE__)
#include <CoreAudio/CoreAudio.h>
#include <pthread.h>
#else
#include <unistd.h>
#endif

namespace cueba::audio {

namespace {
// Retard annoncé par le système pour une sortie ouverte (IAudioBackend::outputLatency) : entre le
// rendu d'une trame et sa sortie de la carte. Ce sont les valeurs du système, pas une mesure.
std::optional<std::chrono::microseconds> reportedLatency(ma_device& device)
{
    const double rate = double(device.playback.internalSampleRate);
    if (rate <= 0.0)
        return std::nullopt;
#if defined(__APPLE__)
    if (device.pContext->backend != ma_backend_coreaudio)
        return std::nullopt;
    // CoreAudio : retard de la carte, marge de sécurité, tampon d'entrée-sortie et retard du
    // premier flux de sortie, en trames de la carte.
    const auto get = [](AudioObjectID object, AudioObjectPropertySelector selector,
                        AudioObjectPropertyScope scope) -> std::optional<UInt32> {
        const AudioObjectPropertyAddress address{selector, scope, kAudioObjectPropertyElementMain};
        UInt32 value = 0;
        UInt32 size = sizeof value;
        if (AudioObjectGetPropertyData(object, &address, 0, nullptr, &size, &value) != noErr)
            return std::nullopt;
        return value;
    };
    const AudioObjectID id = device.coreaudio.deviceObjectIDPlayback;
    const auto latency = get(id, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput);
    const auto safety = get(id, kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput);
    const auto buffer = get(id, kAudioDevicePropertyBufferFrameSize, kAudioObjectPropertyScopeOutput);
    if (!latency || !safety || !buffer)
        return std::nullopt;
    UInt32 streamLatency = 0;
    const AudioObjectPropertyAddress streams{kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput,
                                             kAudioObjectPropertyElementMain};
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(id, &streams, 0, nullptr, &size) == noErr && size >= sizeof(AudioStreamID)) {
        std::vector<AudioStreamID> ids(size / sizeof(AudioStreamID));
        if (AudioObjectGetPropertyData(id, &streams, 0, nullptr, &size, ids.data()) == noErr)
            streamLatency = get(ids[0], kAudioStreamPropertyLatency, kAudioObjectPropertyScopeGlobal).value_or(0);
    }
    const double frames = double(*latency) + double(*safety) + double(*buffer) + double(streamLatency);
    return std::chrono::microseconds(std::llround(frames * 1e6 / rate));
#elif defined(_WIN32)
    if (device.pContext->backend != ma_backend_wasapi)
        return std::nullopt;
    // WASAPI : retard du flux annoncé, plus ce qui attend dans le tampon partagé quand on écrit
    // (le tampon moins une période).
    auto* client = static_cast<IAudioClient*>(device.wasapi.pAudioClientPlayback);
    REFERENCE_TIME latency = 0; // centaines de nanosecondes
    if (!client || FAILED(client->GetStreamLatency(&latency)))
        return std::nullopt;
    const double queued = std::max(0.0, double(device.wasapi.actualBufferSizeInFramesPlayback)
                                            - double(device.playback.internalPeriodSizeInFrames));
    return std::chrono::microseconds(std::llround(double(latency) / 10.0 + queued * 1e6 / rate));
#else
    (void)device;
    return std::nullopt;
#endif
}
} // namespace

namespace {

constexpr ma_uint32 kMaxFrames = 8192; // = Mixer::Config::maxFramesPerRender
constexpr std::int64_t kScanIntervalNs = 500'000'000;

std::int64_t nowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

long currentThreadId()
{
#if defined(_WIN32)
    return static_cast<long>(GetCurrentThreadId());
#elif defined(__APPLE__)
    return static_cast<long>(pthread_mach_thread_np(pthread_self()));
#else
    return static_cast<long>(gettid());
#endif
}

QString backendName(ma_backend b)
{
    switch (b) {
    case ma_backend_wasapi: return QStringLiteral("wasapi");
    case ma_backend_coreaudio: return QStringLiteral("coreaudio");
    case ma_backend_null: return QStringLiteral("null");
    default: return QString::fromUtf8(ma_get_backend_name(b));
    }
}

// Identifiant stable donné par le système : identifiant d'extrémité WASAPI, UID CoreAudio.
QString idToString(ma_backend b, const ma_device_id& id)
{
    switch (b) {
    case ma_backend_wasapi: return QString::fromUtf16(reinterpret_cast<const char16_t*>(id.wasapi));
    case ma_backend_coreaudio: return QString::fromUtf8(id.coreaudio);
    case ma_backend_null: return QStringLiteral("null:%1").arg(id.nullbackend);
    default: return {};
    }
}

struct Found {
    QString persistentId;
    QString name;
    bool isDefault = false;
    ma_device_id id{};
};

} // namespace

struct MiniaudioBackend::Impl {
    struct Stream {
        int handle = 0;
        OutputConfig config;
        QString description; // nom lisible de la sortie
        IRenderer* renderer = nullptr;
        ma_device device{};
        ma_uint32 channels = 0;
        std::atomic<long> tid{0};
        std::atomic<bool> closing{false};
        // États : écrits par les notifications de miniaudio (jamais par le rappel de données).
        std::mutex m;
        StreamState state = StreamState::Starting;
        QString error;
        QString detail;
        std::int64_t changedNs = 0;
        std::optional<std::chrono::microseconds> latency; // annoncé par le système, relevé à l'ouverture
    };

    ma_context context{};
    bool contextReady = false;
    std::mutex mutex; // contexte, flux, liste connue, événements
    std::map<int, std::unique_ptr<Stream>> streams;
    int nextHandle = 1;
    std::set<QString> known;
    std::vector<DeviceEvent> events;
    std::int64_t lastScanNs = 0;

    // Rappel temps réel : seulement des atomiques et le mixeur (aucune allocation, aucun verrou).
    static void onData(ma_device* device, void* output, const void*, ma_uint32 frames)
    {
        auto* s = static_cast<Stream*>(device->pUserData);
        if (s->tid.load(std::memory_order_relaxed) == 0)
            s->tid.store(currentThreadId(), std::memory_order_relaxed);
        auto* out = static_cast<float*>(output);
        while (frames > 0) {
            const ma_uint32 n = std::min(frames, kMaxFrames);
            s->renderer->render(out, n);
            out += static_cast<size_t>(n) * s->channels;
            frames -= n;
        }
    }

    static void onNotification(const ma_device_notification* notification)
    {
        auto* s = static_cast<Stream*>(notification->pDevice->pUserData);
        if (!s)
            return;
        std::lock_guard lock(s->m);
        const bool over = s->state == StreamState::Lost || s->state == StreamState::Error;
        switch (notification->type) {
        case ma_device_notification_type_started:
            if (!over) {
                s->state = StreamState::Running;
                s->changedNs = nowNs();
            }
            break;
        case ma_device_notification_type_stopped:
            if (!over && !s->closing.load()) { // arrêt que nous n'avons pas demandé : sortie perdue
                s->state = s->state == StreamState::Running ? StreamState::Lost : StreamState::Error;
                s->error = s->state == StreamState::Lost
                               ? QStringLiteral("Sortie « %1 » perdue (débranchée ou retirée).").arg(s->description)
                               : QStringLiteral("Ouverture de la sortie « %1 » impossible.").arg(s->description);
                s->detail = QStringLiteral("miniaudio (%1), sortie %2 : arrêtée par le système")
                                .arg(backendName(notification->pDevice->pContext->backend), s->config.deviceId);
                s->changedNs = nowNs();
            }
            break;
        case ma_device_notification_type_rerouted:
            // Ne devrait pas arriver (sortie explicite, routage automatique désactivé) : le son
            // irait ailleurs que sur la sortie choisie. La sortie est déclarée perdue.
            if (!over) {
                s->state = StreamState::Lost;
                s->error = QStringLiteral("Sortie « %1 » remplacée par le système : lecture arrêtée.").arg(s->description);
                s->detail = QStringLiteral("miniaudio : flux redirigé par le système (sortie %1)").arg(s->config.deviceId);
                s->changedNs = nowNs();
            }
            break;
        default: break;
        }
    }

    // Sorties présentes (sous `mutex`). Les tableaux de miniaudio ne valent que jusqu'à l'appel
    // suivant : tout est copié.
    std::vector<Found> scan()
    {
        std::vector<Found> out;
        ma_device_info* playback = nullptr;
        ma_uint32 count = 0;
        if (ma_context_get_devices(&context, &playback, &count, nullptr, nullptr) != MA_SUCCESS)
            return out;
        for (ma_uint32 i = 0; i < count; ++i) {
            Found f;
            f.id = playback[i].id;
            f.persistentId = idToString(context.backend, f.id);
            f.name = QString::fromUtf8(playback[i].name);
            f.isDefault = playback[i].isDefault != 0;
            if (!f.persistentId.isEmpty())
                out.push_back(std::move(f));
        }
        return out;
    }
};

MiniaudioBackend::MiniaudioBackend() : d(std::make_unique<Impl>()) {}

Result<std::unique_ptr<MiniaudioBackend>> MiniaudioBackend::create()
{
    std::unique_ptr<MiniaudioBackend> b(new MiniaudioBackend);
    ma_context_config config = ma_context_config_init();
#ifdef CUEBA_MINIAUDIO_FOR_TESTS
    const ma_backend only[] = {ma_backend_null}; // cible de test : jamais liée à l'application
    const ma_result r = ma_context_init(only, 1, &config, &b->d->context);
#else
    const ma_result r = ma_context_init(nullptr, 0, &config, &b->d->context);
#endif
    if (r != MA_SUCCESS)
        return Error{ErrorCode::IoError,
                     QStringLiteral("Système audio inaccessible (miniaudio : %1).").arg(QString::fromUtf8(ma_result_description(r)))};
    b->d->contextReady = true;
    std::lock_guard lock(b->d->mutex);
    for (const Found& f : b->d->scan()) // les sorties présentes au départ ne sont pas des « apparitions »
        b->d->known.insert(f.persistentId);
    b->d->lastScanNs = nowNs();
    return b;
}

MiniaudioBackend::~MiniaudioBackend()
{
    std::map<int, std::unique_ptr<Impl::Stream>> streams;
    {
        std::lock_guard lock(d->mutex);
        streams.swap(d->streams);
    }
    for (auto& [handle, s] : streams) {
        s->closing.store(true);
        ma_device_uninit(&s->device);
    }
    if (d->contextReady)
        ma_context_uninit(&d->context);
}

QString MiniaudioBackend::name() const { return backendName(d->context.backend); }

std::vector<AudioDeviceInfo> MiniaudioBackend::devices()
{
    std::vector<AudioDeviceInfo> list;
    std::lock_guard lock(d->mutex);
    for (const Found& f : d->scan()) {
        AudioDeviceInfo info;
        info.persistentId = f.persistentId;
        info.name = f.name;
        info.backend = backendName(d->context.backend);
        info.connected = true;
        info.isDefault = f.isDefault;
        ma_device_info detail{};
        if (ma_context_get_device_info(&d->context, ma_device_type_playback, &f.id, &detail) == MA_SUCCESS) {
            bool anyChannels = false;
            for (ma_uint32 i = 0; i < detail.nativeDataFormatCount; ++i) {
                const auto& fmt = detail.nativeDataFormats[i];
                if (fmt.channels == 0)
                    anyChannels = true; // « tout nombre de canaux » selon le système
                info.maxOutputChannels = std::max(info.maxOutputChannels, static_cast<int>(fmt.channels));
                if (fmt.sampleRate != 0)
                    info.sampleRates.push_back(static_cast<int>(fmt.sampleRate));
            }
            // Le système accepte tout nombre de canaux sans en annoncer un : stéréo, la plus
            // petite valeur qui ne suppose rien de la sortie (seul le backend « null » des tests le fait).
            if (info.maxOutputChannels == 0 && anyChannels)
                info.maxOutputChannels = 2;
            std::sort(info.sampleRates.begin(), info.sampleRates.end());
            info.sampleRates.erase(std::unique(info.sampleRates.begin(), info.sampleRates.end()), info.sampleRates.end());
        }
        list.push_back(std::move(info));
    }
    return list;
}

Result<int> MiniaudioBackend::openOutput(const OutputConfig& config, IRenderer* renderer)
{
    if (config.channels < 1 || config.channels > MA_MAX_CHANNELS || config.sampleRate <= 0 || !renderer)
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Configuration de sortie invalide.")};
    std::lock_guard lock(d->mutex);
    std::optional<Found> target;
    for (Found& f : d->scan())
        if (f.persistentId == config.deviceId)
            target = std::move(f);
    if (!target)
        return Error{ErrorCode::NotFound, QStringLiteral("Sortie « %1 » absente.").arg(config.deviceId)};

    auto s = std::make_unique<Impl::Stream>();
    s->config = config;
    s->description = target->name;
    s->renderer = renderer;
    ma_device_config dc = ma_device_config_init(ma_device_type_playback);
    dc.playback.pDeviceID = &target->id;
    dc.playback.format = ma_format_f32;
    dc.playback.channels = static_cast<ma_uint32>(config.channels);
    dc.sampleRate = static_cast<ma_uint32>(config.sampleRate);
    dc.periodSizeInFrames = static_cast<ma_uint32>(config.periodFrames);
    dc.performanceProfile = ma_performance_profile_low_latency;
    dc.dataCallback = Impl::onData;
    dc.notificationCallback = Impl::onNotification;
    dc.pUserData = s.get();
    dc.wasapi.noAutoStreamRouting = MA_TRUE;     // jamais vers une autre sortie
    dc.wasapi.usage = ma_wasapi_usage_pro_audio; // fil du rappel en MMCSS « Pro Audio »
    // Canal n du flux = canal physique n, sans remixage ni réordonnancement (comme P3-7 sous
    // PipeWire) : jamais de mélange (mode « simple » : canaux en trop ignorés, manquants muets) ;
    // et si la disposition annoncée par la sortie diffère de celle du flux, la sortie est rouverte
    // avec la disposition de la sortie elle-même, pour qu'aucune conversion n'ait lieu.
    dc.playback.channelMixMode = ma_channel_mix_mode_simple;
    const auto openError = [&](ma_result r) {
        return Error{ErrorCode::IoError, QStringLiteral("Ouverture de la sortie « %1 » impossible (miniaudio : %2).")
                                             .arg(target->name, QString::fromUtf8(ma_result_description(r)))};
    };
    if (const ma_result r = ma_device_init(&d->context, &dc, &s->device); r != MA_SUCCESS)
        return openError(r);
    ma_channel deviceMap[MA_MAX_CHANNELS]{};
    const ma_uint32 channels = s->device.playback.channels;
    if (s->device.playback.internalChannels == channels &&
        !ma_channel_map_is_equal(s->device.playback.channelMap, s->device.playback.internalChannelMap, channels)) {
        std::copy_n(s->device.playback.internalChannelMap, channels, deviceMap);
        s->closing.store(true);
        ma_device_uninit(&s->device);
        s->closing.store(false);
        s->device = ma_device{};
        dc.playback.pChannelMap = deviceMap;
        if (const ma_result r = ma_device_init(&d->context, &dc, &s->device); r != MA_SUCCESS)
            return openError(r);
    }
    s->channels = s->device.playback.channels;
    // Période réelle du système (en trames de son côté, à sa fréquence) : mesure « en retard » (K40).
    if (const ma_uint32 rate = s->device.playback.internalSampleRate; rate > 0)
        renderer->setSystemPeriod(std::chrono::microseconds(
            std::int64_t(s->device.playback.internalPeriodSizeInFrames) * 1000000 / rate));
    if (const ma_result r = ma_device_start(&s->device); r != MA_SUCCESS) {
        s->closing.store(true);
        ma_device_uninit(&s->device);
        return Error{ErrorCode::IoError, QStringLiteral("Démarrage de la sortie « %1 » impossible (miniaudio : %2).")
                                             .arg(target->name, QString::fromUtf8(ma_result_description(r)))};
    }
    s->latency = reportedLatency(s->device);
    const int handle = d->nextHandle++;
    s->handle = handle;
    {
        std::lock_guard sl(s->m);
        if (s->changedNs == 0)
            s->changedNs = nowNs();
    }
    d->streams[handle] = std::move(s);
    return handle;
}

std::optional<std::chrono::microseconds> MiniaudioBackend::outputLatency(int handle)
{
    std::lock_guard lock(d->mutex);
    const auto it = d->streams.find(handle);
    return it == d->streams.end() ? std::nullopt : it->second->latency;
}

void MiniaudioBackend::closeOutput(int handle)
{
    std::unique_ptr<Impl::Stream> s;
    {
        std::lock_guard lock(d->mutex);
        if (auto it = d->streams.find(handle); it != d->streams.end()) {
            s = std::move(it->second);
            d->streams.erase(it);
        }
    }
    if (s) { // hors du verrou : ma_device_uninit attend la fin du rappel en cours
        s->closing.store(true);
        ma_device_uninit(&s->device);
    }
}

StreamStatus MiniaudioBackend::status(int handle)
{
    StreamStatus st;
    std::lock_guard lock(d->mutex);
    const auto it = d->streams.find(handle);
    if (it == d->streams.end()) {
        st.state = StreamState::Error;
        st.error = QStringLiteral("Flux inconnu.");
        return st;
    }
    Impl::Stream& s = *it->second;
    std::lock_guard sl(s.m);
    st.state = s.state;
    st.error = s.error;
    st.detail = s.detail;
    st.changedNs = s.changedNs;
    st.dataThread = s.tid.load();
    switch (d->context.backend) {
    case ma_backend_wasapi: st.scheduling = QStringLiteral("MMCSS « Pro Audio » (demandé)"); break;
    case ma_backend_coreaudio: st.scheduling = QStringLiteral("fil d'E/S temps réel de CoreAudio"); break;
    default: break;
    }
    return st;
}

std::vector<DeviceEvent> MiniaudioBackend::takeDeviceEvents()
{
    std::lock_guard lock(d->mutex);
    const std::int64_t now = nowNs();
    if (now - d->lastScanNs >= kScanIntervalNs) {
        d->lastScanNs = now;
        std::set<QString> present;
        for (const Found& f : d->scan())
            present.insert(f.persistentId);
        for (const QString& id : present)
            if (!d->known.count(id))
                d->events.push_back({DeviceEvent::Type::Added, id, now});
        for (const QString& id : d->known)
            if (!present.count(id))
                d->events.push_back({DeviceEvent::Type::Removed, id, now});
        d->known = std::move(present);
    }
    std::vector<DeviceEvent> out = std::move(d->events);
    d->events.clear();
    return out;
}

} // namespace cueba::audio
