#include "SourceReader.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

#include <algorithm>

namespace cueba::audio {

namespace {

QString ffmpegError(int code)
{
    char buf[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(code, buf, sizeof buf);
    return QString::fromUtf8(buf);
}

Error openError(const QString& path, const QString& what)
{
    return Error{ErrorCode::IoError, QStringLiteral("Lecture de « %1 » impossible : %2.").arg(path, what)};
}

// Conteneur et décodeur ouverts sur le premier flux audio.
struct Opened {
    AVFormatContext* format = nullptr;
    AVCodecContext* codec = nullptr;
    int stream = -1;
    ~Opened()
    {
        avcodec_free_context(&codec);
        avformat_close_input(&format);
    }
};

Result<void> openMedia(const QString& path, Opened& o)
{
    const QByteArray file = path.toUtf8();
    if (int r = avformat_open_input(&o.format, file.constData(), nullptr, nullptr); r < 0)
        return openError(path, ffmpegError(r));
    if (int r = avformat_find_stream_info(o.format, nullptr); r < 0)
        return openError(path, ffmpegError(r));
    const AVCodec* decoder = nullptr;
    o.stream = av_find_best_stream(o.format, AVMEDIA_TYPE_AUDIO, -1, -1, &decoder, 0);
    if (o.stream < 0 || !decoder)
        return openError(path, QStringLiteral("aucun flux audio décodable"));
    o.codec = avcodec_alloc_context3(decoder);
    if (!o.codec)
        return openError(path, QStringLiteral("mémoire insuffisante"));
    avcodec_parameters_to_context(o.codec, o.format->streams[o.stream]->codecpar);
    o.codec->pkt_timebase = o.format->streams[o.stream]->time_base;
    if (int r = avcodec_open2(o.codec, decoder, nullptr); r < 0)
        return openError(path, ffmpegError(r));
    return {};
}

MediaInfo describe(const QString& path, const Opened& o)
{
    MediaInfo info;
    info.path = path;
    info.format = QString::fromUtf8(o.format->iformat->name);
    info.codec = QString::fromUtf8(o.codec->codec->name);
    info.sampleRate = o.codec->sample_rate;
    info.channels = o.codec->ch_layout.nb_channels;
    if (o.codec->ch_layout.order != AV_CHANNEL_ORDER_UNSPEC)
        for (int c = 0; c < info.channels; ++c) {
            char name[32] = {0};
            av_channel_name(name, sizeof name, av_channel_layout_channel_from_index(&o.codec->ch_layout, static_cast<unsigned>(c)));
            info.channelNames << QString::fromUtf8(name);
        }
    const AVStream* s = o.format->streams[o.stream];
    if (s->duration != AV_NOPTS_VALUE && s->duration > 0)
        info.duration = MediaTime(av_rescale_q(s->duration, s->time_base, AVRational{1, 1000000}));
    else if (o.format->duration != AV_NOPTS_VALUE && o.format->duration > 0)
        info.duration = MediaTime(av_rescale(o.format->duration, 1000000, AV_TIME_BASE));
    return info;
}

} // namespace

Result<MediaInfo> probe(const QString& path)
{
    Opened o;
    if (auto r = openMedia(path, o); !r.ok())
        return r.error();
    return describe(path, o);
}

Result<std::int64_t> countFrames(const QString& path)
{
    Opened o;
    if (auto r = openMedia(path, o); !r.ok())
        return r.error();
    AVPacket* packet = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    std::int64_t total = 0;
    bool flushing = false;
    for (;;) {
        const int r = avcodec_receive_frame(o.codec, frame);
        if (r == 0) {
            total += frame->nb_samples;
            continue;
        }
        if (r == AVERROR_EOF)
            break;
        if (flushing)
            break;
        const int rp = av_read_frame(o.format, packet);
        if (rp < 0) {
            avcodec_send_packet(o.codec, nullptr);
            flushing = true;
        } else {
            if (packet->stream_index == o.stream)
                avcodec_send_packet(o.codec, packet);
            av_packet_unref(packet);
        }
    }
    av_frame_free(&frame);
    av_packet_free(&packet);
    return total;
}

Result<StreamsInfo> probeStreams(const QString& path)
{
    AVFormatContext* format = nullptr;
    const QByteArray file = path.toUtf8();
    if (int r = avformat_open_input(&format, file.constData(), nullptr, nullptr); r < 0)
        return openError(path, ffmpegError(r));
    StreamsInfo info;
    if (int r = avformat_find_stream_info(format, nullptr); r < 0) {
        avformat_close_input(&format);
        return openError(path, ffmpegError(r));
    }
    info.format = QString::fromUtf8(format->iformat->name);
    const bool imageDemuxer = info.format == u"image2" || info.format.endsWith(QStringLiteral("_pipe"));
    for (unsigned i = 0; i < format->nb_streams; ++i) {
        const AVStream* st = format->streams[i];
        if (st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
            info.hasAudio = true;
        else if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            if (st->disposition & AV_DISPOSITION_ATTACHED_PIC)
                info.hasCoverArt = true;
            else if (imageDemuxer)
                info.isImage = true;
            else
                info.hasVideo = true;
        }
    }
    avformat_close_input(&format);
    return info;
}

QStringList readableExtensions()
{
    QStringList list;
    void* it = nullptr;
    while (const AVInputFormat* f = av_demuxer_iterate(&it)) {
        const QString name = QString::fromUtf8(f->name);
        if (name == u"image2" || name.endsWith(QStringLiteral("_pipe")))
            continue; // images fixes
        if (f->extensions)
            for (const QString& e : QString::fromUtf8(f->extensions).split(QLatin1Char(','), Qt::SkipEmptyParts))
                list << e.trimmed().toLower();
    }
    // Certains démultiplexeurs reconnaissent leurs fichiers au contenu seulement et ne déclarent
    // aucune extension (« wav » ; « ogg » lit aussi « .opus ») : on ajoute les extensions des
    // multiplexeurs de notre FFmpeg qui portent du son (ce qui exclut les formats d'image).
    it = nullptr;
    while (const AVOutputFormat* m = av_muxer_iterate(&it))
        if (m->audio_codec != AV_CODEC_ID_NONE && m->extensions)
            for (const QString& e : QString::fromUtf8(m->extensions).split(QLatin1Char(','), Qt::SkipEmptyParts))
                list << e.trimmed().toLower();
    list.removeDuplicates();
    list.sort();
    return list;
}

Result<std::optional<std::int64_t>> headerFrameCount(const QString& path)
{
    Opened o;
    if (auto r = openMedia(path, o); !r.ok())
        return r.error();
    const AVStream* s = o.format->streams[o.stream];
    const int rate = o.codec->sample_rate;
    const QByteArray demuxer(o.format->iformat->name);
    const AVCodecID id = o.codec->codec_id;
    const bool pcm = id >= AV_CODEC_ID_FIRST_AUDIO && id < AV_CODEC_ID_ADPCM_IMA_QT; // famille PCM de FFmpeg
    const bool exactContainer = (pcm && (demuxer == "wav" || demuxer == "aiff" || demuxer == "w64"))
                                || (id == AV_CODEC_ID_FLAC && demuxer == "flac");
    // Le compte est en échantillons seulement si la base de temps du flux est 1 / fréquence.
    if (exactContainer && s->duration != AV_NOPTS_VALUE && s->duration > 0 && s->time_base.num == 1
        && s->time_base.den == rate && s->start_time <= 0)
        return std::optional<std::int64_t>(s->duration);
    return std::optional<std::int64_t>();
}

Result<FrameCount> exactFrameCount(const QString& path)
{
    std::int64_t header = 0;
    int rate = 0;
    {
        Opened o;
        if (auto r = openMedia(path, o); !r.ok())
            return r.error();
        rate = o.codec->sample_rate;
    }
    auto fromHeader = headerFrameCount(path);
    if (!fromHeader.ok())
        return fromHeader.error();
    header = fromHeader.value().value_or(0);
    if (header > 0)
        return FrameCount{header, rate, true};
    auto counted = countFrames(path);
    if (!counted.ok())
        return counted.error();
    return FrameCount{counted.value(), rate, false};
}

// ---------------------------------------------------------------------------------------------

struct SourceReader::Impl {
    Opened media;
    SwrContext* swr = nullptr;
    AVPacket* packet = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    QString path;
    int sourceRate = 0;
    AVSampleFormat sourceFormat = AV_SAMPLE_FMT_NONE;
    std::int64_t in = 0;                 // début de zone, trames de la source
    std::optional<std::int64_t> out;     // fin de zone (exclue), trames de la source
    std::int64_t nextPosition = 0;       // position supposée de la prochaine trame décodée
    // Début réel du contenu dans le flux (délai de l'encodeur, MP3 : 1 105 trames chez LAME),
    // trames de la source : toutes les positions (zone, saut) sont comptées à partir de lui,
    // comme le décodage depuis le début (étape 6b, mesuré).
    std::int64_t origin = 0;
    // Pré-lecture d'un positionnement : on repart 0,5 s avant la cible pour que le décodeur soit
    // remis en route (MP3, mesuré : sans elle, ~2 000 trames de silence puis ~1 000 déformées ; en
    // débit variable, jusqu'à 8 images muettes, soit ~0,2 s) ; tout ce qui précède la cible est
    // écarté. 0 pour les formats sans perte (PCM, FLAC, ALAC : chaque trame se décode seule).
    std::int64_t preroll = 0;
    bool demuxEof = false;
    bool regionDone = false;             // fin de la zone atteinte pour la boucle en cours
    ~Impl()
    {
        swr_free(&swr);
        av_frame_free(&frame);
        av_packet_free(&packet);
    }
};

SourceReader::SourceReader() : d(std::make_unique<Impl>()) {}
SourceReader::~SourceReader() = default;

Result<MediaInfo> SourceReader::open(const QString& path, int outputRate, bool driftCorrection)
{
    d = std::make_unique<Impl>();
    m_pending.clear();
    m_pendingPos = 0;
    m_finished = false;
    m_error.reset();
    m_loopIndex = 0;
    if (auto r = openMedia(path, d->media); !r.ok())
        return r.error();
    d->path = path;
    d->sourceRate = d->media.codec->sample_rate;
    d->sourceFormat = d->media.codec->sample_fmt;
    m_channels = d->media.codec->ch_layout.nb_channels;
    m_outputRate = outputRate;
    if (m_channels <= 0 || d->sourceRate <= 0)
        return openError(path, QStringLiteral("format audio inconnu"));
    {
        const AVStream* st = d->media.format->streams[d->media.stream];
        if (st->start_time != AV_NOPTS_VALUE && st->start_time > 0)
            d->origin = av_rescale_q(st->start_time, st->time_base, AVRational{1, d->sourceRate});
        const AVCodecDescriptor* desc = avcodec_descriptor_get(d->media.codec->codec_id);
        // FFmpeg déclare « intra » la plupart des codecs audio, MP3 compris : le critère est la perte.
        const bool lossy = !desc || (desc->props & AV_CODEC_PROP_LOSSY);
        d->preroll = lossy ? std::max<std::int64_t>(st->codecpar->seek_preroll, d->sourceRate / 2) : 0;
    }
    const int r = swr_alloc_set_opts2(&d->swr, &d->media.codec->ch_layout, AV_SAMPLE_FMT_FLT, outputRate,
                                      &d->media.codec->ch_layout, d->sourceFormat, d->sourceRate, 0, nullptr);
    m_driftCorrection = driftCorrection;
    if (r >= 0 && driftCorrection)
        av_opt_set_int(d->swr, "flags", SWR_FLAG_RESAMPLE, 0);
    if (r < 0 || swr_init(d->swr) < 0)
        return openError(path, QStringLiteral("conversion impossible vers %1 Hz").arg(outputRate));
    return describe(path, d->media);
}

void SourceReader::setRegion(MediaTime in, std::optional<MediaTime> out, int loops)
{
    d->in = av_rescale(in.count(), d->sourceRate, 1000000);
    d->out = out ? std::optional<std::int64_t>(av_rescale(out->count(), d->sourceRate, 1000000)) : std::nullopt;
    m_loops = loops < 0 ? 1 : loops;
    if (d->in > 0)
        (void)seek(MediaTime(0));
}

Result<void> SourceReader::seek(MediaTime position)
{
    const std::int64_t target = d->in + av_rescale(position.count(), d->sourceRate, 1000000);
    if (int r = seekStream(target); r < 0) {
        // Certains flux ne savent pas se positionner : on relit depuis le début.
        if (avformat_seek_file(d->media.format, d->media.stream, INT64_MIN, 0, 0, 0) < 0)
            return Error{ErrorCode::IoError, QStringLiteral("Positionnement impossible dans « %1 » : %2.")
                                                 .arg(d->path, ffmpegError(r))};
    }
    avcodec_flush_buffers(d->media.codec);
    d->demuxEof = false;
    d->regionDone = false;
    d->nextPosition = 0;
    // Les trames antérieures à « target » seront écartées au décodage.
    m_pending.clear();
    m_pendingPos = 0;
    m_finished = false;
    m_endFadeApplied = false;
    m_seekTarget = target;
    m_emitted = 0;
    m_convertedNominal = 0.0;
    m_convertedOut = 0;
    m_resamplerDelay = 0.0;
    m_passStarts = {{m_loopIndex, -av_rescale(position.count(), m_outputRate, 1000000)}};
    return {};
}

void SourceReader::setEndFade(MediaTime duration, FadeCurve curve)
{
    m_endFadeFrames = duration.count() > 0 ? static_cast<std::size_t>(av_rescale(duration.count(), m_outputRate, 1000000)) : 0;
    m_endFadeCurve = curve;
}

void SourceReader::setRateRatio(double ratio)
{
    m_ratio = std::clamp(ratio, 1.0 - kMaxRatioDeviation, 1.0 + kMaxRatioDeviation);
}

std::size_t SourceReader::read(float* destination, std::size_t frames)
{
    std::size_t written = 0;
    const auto ch = static_cast<std::size_t>(m_channels);
    while (written < frames) {
        const std::size_t available = (m_pending.size() - m_pendingPos) / ch;
        // Avance gardée pour le fondu de fin : on ne rend une trame que si celles du fondu qui la
        // suivent sont déjà décodées, ou si la lecture est finie (on sait alors où est la fin).
        if (!m_finished && available < (frames - written) + m_endFadeFrames) {
            if (m_pendingPos > 0) { // trames déjà rendues retirées avant d'en ajouter
                m_pending.erase(m_pending.begin(), m_pending.begin() + static_cast<std::ptrdiff_t>(m_pendingPos));
                m_pendingPos = 0;
            }
            if (decodeMore())
                continue;
            if (!m_finished)
                break; // erreur (voir error())
        }
        if (m_finished && !m_endFadeApplied)
            applyEndFade();
        const std::size_t ready = (m_pending.size() - m_pendingPos) / ch;
        if (ready == 0)
            break;
        const std::size_t n = std::min(ready, frames - written);
        std::copy_n(m_pending.data() + m_pendingPos, n * ch, destination + written * ch);
        m_pendingPos += n * ch;
        written += n;
        m_emitted += static_cast<std::int64_t>(n);
    }
    return written;
}

void SourceReader::applyEndFade()
{
    m_endFadeApplied = true;
    if (m_endFadeFrames == 0 || m_error)
        return;
    // Toute la fin de la lecture est dans m_pending : la trame à « d » trames de la fin (d = 1
    // pour la dernière) reçoit le gain de sortie correspondant ; la dernière est à zéro.
    const auto ch = static_cast<std::size_t>(m_channels);
    const std::size_t remaining = (m_pending.size() - m_pendingPos) / ch;
    const std::size_t count = std::min(remaining, m_endFadeFrames);
    float* tail = m_pending.data() + m_pending.size() - count * ch;
    for (std::size_t k = 0; k < count; ++k) {
        const std::size_t fromEnd = count - k; // 1 … count
        const float gain = fadeInGain(m_endFadeCurve, static_cast<float>(fromEnd - 1) / static_cast<float>(m_endFadeFrames));
        for (std::size_t c = 0; c < ch; ++c)
            tail[k * ch + c] *= gain;
    }
}

// Convertit une partie [first, first + count[ de la trame décodée et l'ajoute aux trames en attente.
static void convertInto(SwrContext* swr, const AVFrame* f, int first, int count, int channels, std::vector<float>& pending)
{
    const uint8_t* inputs[AV_NUM_DATA_POINTERS] = {};
    const int bytes = av_get_bytes_per_sample(static_cast<AVSampleFormat>(f->format));
    const bool planar = av_sample_fmt_is_planar(static_cast<AVSampleFormat>(f->format));
    const int planes = planar ? channels : 1;
    for (int p = 0; p < planes && p < AV_NUM_DATA_POINTERS; ++p)
        inputs[p] = f->extended_data[p] + static_cast<std::ptrdiff_t>(first) * bytes * (planar ? 1 : channels);
    const int capacity = swr_get_out_samples(swr, count);
    const std::size_t at = pending.size();
    pending.resize(at + static_cast<std::size_t>(std::max(capacity, 0)) * static_cast<std::size_t>(channels));
    uint8_t* output = reinterpret_cast<uint8_t*>(pending.data() + at);
    const int got = swr_convert(swr, &output, capacity, inputs, count);
    pending.resize(at + static_cast<std::size_t>(std::max(got, 0)) * static_cast<std::size_t>(channels));
}

// Place le démuxeur avant « target » (trames du contenu), pré-lecture comprise ; au début du flux
// si la pré-lecture le dépasse. Les trames antérieures à la cible sont écartées au décodage.
int SourceReader::seekStream(std::int64_t target)
{
    const AVStream* s = d->media.format->streams[d->media.stream];
    const std::int64_t from = target - d->preroll;
    const std::int64_t ts = from <= 0 ? 0 : av_rescale_q(from + d->origin, AVRational{1, d->sourceRate}, s->time_base);
    return av_seek_frame(d->media.format, d->media.stream, ts, AVSEEK_FLAG_BACKWARD);
}

bool SourceReader::decodeMore()
{
    auto& m = d->media;
    for (;;) {
        if (d->regionDone) {
            endOfRegion();
            return !m_pending.empty() || !m_finished;
        }
        const int r = avcodec_receive_frame(m.codec, d->frame);
        if (r == 0) {
            const AVFrame* f = d->frame;
            const AVStream* s = m.format->streams[m.stream];
            std::int64_t pos = d->nextPosition;
            if (f->pts != AV_NOPTS_VALUE)
                pos = av_rescale_q(f->pts, s->time_base, AVRational{1, d->sourceRate}) - d->origin;
            d->nextPosition = pos + f->nb_samples;
            // Trames gardées : [max(pos, début), min(pos + n, fin)[, et rien avant une cible de positionnement.
            const std::int64_t lower = std::max(d->in, m_seekTarget);
            const std::int64_t first = std::max<std::int64_t>(lower - pos, 0);
            std::int64_t last = f->nb_samples;
            if (d->out)
                last = std::min<std::int64_t>(last, *d->out - pos);
            if (last > first) {
                const int count = static_cast<int>(last - first);
                // Synchronisation entre cartes : les trames produites par cette conversion en
                // contiennent « delta » de plus (ou de moins) ; le reste fractionnaire est reporté,
                // pour que la moyenne soit exacte.
                const double nominalOut = double(count) * m_outputRate / d->sourceRate;
                if (m_driftCorrection) {
                    const double wanted = (m_ratio - 1.0) * nominalOut + m_ratioRemainder;
                    const int delta = static_cast<int>(std::lround(wanted));
                    m_ratioRemainder = wanted - delta;
                    swr_set_compensation(d->swr, delta, std::max(static_cast<int>(std::lround(nominalOut)), 1));
                }
                const std::size_t before = m_pending.size();
                convertInto(d->swr, f, static_cast<int>(first), count, m_channels, m_pending);
                m_convertedNominal += nominalOut;
                m_convertedOut += static_cast<std::int64_t>((m_pending.size() - before) / static_cast<std::size_t>(m_channels));
                m_resamplerDelay = double(std::max<std::int64_t>(swr_get_delay(d->swr, m_outputRate), 0));
            }
            if (d->out && pos + f->nb_samples >= *d->out)
                d->regionDone = true;
            av_frame_unref(d->frame);
            if (!m_pending.empty())
                return true;
            continue;
        }
        if (r == AVERROR_EOF) {
            d->regionDone = true;
            continue;
        }
        if (r != AVERROR(EAGAIN)) {
            m_error = Error{ErrorCode::IoError, QStringLiteral("Décodage de « %1 » interrompu : %2.").arg(d->path, ffmpegError(r))};
            m_finished = true;
            return false;
        }
        if (d->demuxEof)
            continue; // le décodeur rend ses dernières trames, puis AVERROR_EOF
        const int rp = av_read_frame(m.format, d->packet);
        if (rp < 0) {
            d->demuxEof = true;
            avcodec_send_packet(m.codec, nullptr);
            continue;
        }
        if (d->packet->stream_index == m.stream)
            avcodec_send_packet(m.codec, d->packet);
        av_packet_unref(d->packet);
    }
}

void SourceReader::endOfRegion()
{
    d->regionDone = false;
    const bool again = m_loops == 0 || m_loopIndex + 1 < m_loops;
    if (again) {
        // Boucle : retour au début de la zone ; le rééchantillonneur n'est pas vidé, la suite
        // est donc continue à travers la jonction.
        ++m_loopIndex;
        // La nouvelle passe commence après tout ce qui a été rendu ou converti jusqu'ici.
        m_passStarts.emplace_back(m_loopIndex, m_emitted + static_cast<std::int64_t>((m_pending.size() - m_pendingPos) /
                                                                                     static_cast<std::size_t>(m_channels)));
        if (m_passStarts.size() > 16)
            m_passStarts.pop_front();
        m_seekTarget = 0; // seul le début de zone compte désormais
        if (seekStream(d->in) < 0)
            avformat_seek_file(d->media.format, d->media.stream, INT64_MIN, 0, 0, 0);
        avcodec_flush_buffers(d->media.codec);
        d->demuxEof = false;
        d->nextPosition = 0;
        return;
    }
    // Dernière boucle : on vide le rééchantillonneur (ses dernières trames), puis c'est fini.
    for (;;) {
        const std::size_t at = m_pending.size();
        const int capacity = std::max(swr_get_out_samples(d->swr, 0), 0) + 32;
        m_pending.resize(at + static_cast<std::size_t>(capacity) * static_cast<std::size_t>(m_channels));
        uint8_t* output = reinterpret_cast<uint8_t*>(m_pending.data() + at);
        const int got = swr_convert(d->swr, &output, capacity, nullptr, 0);
        m_pending.resize(at + static_cast<std::size_t>(std::max(got, 0)) * static_cast<std::size_t>(m_channels));
        m_convertedOut += std::max(got, 0); // trames retenues par le filtre : leur source est déjà comptée
        m_resamplerDelay = 0.0;
        if (got <= 0)
            break;
    }
    m_finished = true;
}

} // namespace cueba::audio
