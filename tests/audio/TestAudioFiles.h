#pragma once

// Fichiers audio de test fabriqués pendant les tests avec les encodeurs natifs de notre FFmpeg
// LGPL : sinusoïdes de fréquence connue, une par canal. Aucun fichier binaire dans le dépôt, sauf
// le MP3 (pas d'encodeur MP3 en LGPL), voir tests/data/README.md.

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
}

#include <QString>

#include <cmath>
#include <vector>

namespace cueba::test {

struct ToneSpec {
    QString path;
    const char* format;   // « wav », « aiff », « flac », « ipod » (m4a), « ogg »
    const char* codec;    // « pcm_s16le », « pcm_s24le », « pcm_f32le », « pcm_s16be », « flac », « aac », « opus », « vorbis »…
    int rate = 48000;
    int channels = 2;
    long frames = 48000;
    std::vector<double> frequencies; // une par canal
    double amplitude = 0.5;
};

// Écrit le fichier ; renvoie un message d'erreur vide en cas de succès.
inline QString writeTones(const ToneSpec& s)
{
    AVFormatContext* oc = nullptr;
    const QByteArray path = s.path.toUtf8();
    if (avformat_alloc_output_context2(&oc, nullptr, s.format, path.constData()) < 0)
        return QStringLiteral("format %1 indisponible").arg(QLatin1String(s.format));
    const AVCodec* codec = avcodec_find_encoder_by_name(s.codec);
    if (!codec) {
        avformat_free_context(oc);
        return QStringLiteral("encodeur %1 indisponible").arg(QLatin1String(s.codec));
    }
    AVStream* st = avformat_new_stream(oc, nullptr);
    AVCodecContext* c = avcodec_alloc_context3(codec);
    c->sample_rate = s.rate;
    av_channel_layout_default(&c->ch_layout, s.channels);
    const void* formats = nullptr;
    int count = 0;
    avcodec_get_supported_config(c, codec, AV_CODEC_CONFIG_SAMPLE_FORMAT, 0, &formats, &count);
    c->sample_fmt = count > 0 ? static_cast<const AVSampleFormat*>(formats)[0] : AV_SAMPLE_FMT_S16;
    c->time_base = AVRational{1, s.rate};
    c->bit_rate = 96000L * s.channels;
    c->strict_std_compliance = FF_COMPLIANCE_EXPERIMENTAL; // encodeurs natifs opus et vorbis
    if (oc->oformat->flags & AVFMT_GLOBALHEADER)
        c->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    QString error;
    if (avcodec_open2(c, codec, nullptr) < 0)
        error = QStringLiteral("ouverture de l'encodeur %1 impossible").arg(QLatin1String(s.codec));
    if (error.isEmpty()) {
        avcodec_parameters_from_context(st->codecpar, c);
        st->time_base = c->time_base;
        if (avio_open(&oc->pb, path.constData(), AVIO_FLAG_WRITE) < 0 || avformat_write_header(oc, nullptr) < 0)
            error = QStringLiteral("écriture de %1 impossible").arg(s.path);
    }
    if (error.isEmpty()) {
        const int frameSize = c->frame_size > 0 ? c->frame_size : 1024;
        AVFrame* f = av_frame_alloc();
        AVPacket* pkt = av_packet_alloc();
        const bool planar = av_sample_fmt_is_planar(c->sample_fmt);
        const auto drain = [&] {
            while (avcodec_receive_packet(c, pkt) == 0) {
                av_packet_rescale_ts(pkt, c->time_base, st->time_base);
                pkt->stream_index = st->index;
                av_interleaved_write_frame(oc, pkt);
            }
        };
        for (long pos = 0; pos < s.frames; pos += frameSize) {
            const int n = static_cast<int>(std::min<long>(frameSize, s.frames - pos));
            f->nb_samples = n;
            f->format = c->sample_fmt;
            av_channel_layout_copy(&f->ch_layout, &c->ch_layout);
            f->sample_rate = s.rate;
            av_frame_get_buffer(f, 0);
            for (int i = 0; i < n; ++i)
                for (int ch = 0; ch < s.channels; ++ch) {
                    const double x = s.amplitude * std::sin(2.0 * M_PI * s.frequencies[static_cast<size_t>(ch)] *
                                                            static_cast<double>(pos + i) / s.rate);
                    const int idx = planar ? i : i * s.channels + ch;
                    uint8_t* plane = f->extended_data[planar ? ch : 0];
                    switch (av_get_packed_sample_fmt(c->sample_fmt)) {
                    case AV_SAMPLE_FMT_FLT: reinterpret_cast<float*>(plane)[idx] = static_cast<float>(x); break;
                    case AV_SAMPLE_FMT_DBL: reinterpret_cast<double*>(plane)[idx] = x; break;
                    case AV_SAMPLE_FMT_S16: reinterpret_cast<int16_t*>(plane)[idx] = static_cast<int16_t>(std::lround(x * 32767)); break;
                    case AV_SAMPLE_FMT_S32: reinterpret_cast<int32_t*>(plane)[idx] = static_cast<int32_t>(std::lround(x * 2147483647.0)); break;
                    default: break;
                    }
                }
            f->pts = pos;
            avcodec_send_frame(c, f);
            drain();
            av_frame_unref(f);
        }
        avcodec_send_frame(c, nullptr);
        drain();
        av_write_trailer(oc);
        av_packet_free(&pkt);
        av_frame_free(&f);
    }
    avcodec_free_context(&c);
    if (oc->pb)
        avio_closep(&oc->pb);
    avformat_free_context(oc);
    return error;
}

} // namespace cueba::test
