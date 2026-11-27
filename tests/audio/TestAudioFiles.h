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

#include <algorithm>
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
    double sweep = 0.0; // balayage : phase 2π(f·t + sweep·t²) (0 : sinusoïde ; sinon chaque instant est unique)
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
                    const double t = static_cast<double>(pos + i) / s.rate;
                    const double x = s.amplitude * std::sin(2.0 * M_PI * (s.frequencies[static_cast<size_t>(ch)] * t + s.sweep * t * t));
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

// Petit fichier vidéo (étape 7 : reconnaissance par le contenu) : « mpeg4 » 64 × 48, 25 images à
// 25 i/s dans le conteneur « format » (« mp4 »…), avec ou sans piste son (« aac », 1 s).
inline QString writeVideo(const QString& file, const char* format, bool withAudio)
{
    AVFormatContext* oc = nullptr;
    const QByteArray path = file.toUtf8();
    if (avformat_alloc_output_context2(&oc, nullptr, format, path.constData()) < 0)
        return QStringLiteral("format %1 indisponible").arg(QLatin1String(format));
    QString error;
    const AVCodec* vcodec = avcodec_find_encoder_by_name("mpeg4");
    const AVCodec* acodec = withAudio ? avcodec_find_encoder_by_name("aac") : nullptr;
    if (!vcodec || (withAudio && !acodec)) {
        avformat_free_context(oc);
        return QStringLiteral("encodeur vidéo ou audio indisponible");
    }
    AVStream* vs = avformat_new_stream(oc, nullptr);
    AVCodecContext* v = avcodec_alloc_context3(vcodec);
    v->width = 64;
    v->height = 48;
    v->pix_fmt = AV_PIX_FMT_YUV420P;
    v->time_base = AVRational{1, 25};
    v->framerate = AVRational{25, 1};
    v->bit_rate = 200000;
    if (oc->oformat->flags & AVFMT_GLOBALHEADER)
        v->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    AVStream* as = nullptr;
    AVCodecContext* a = nullptr;
    if (avcodec_open2(v, vcodec, nullptr) < 0)
        error = QStringLiteral("ouverture de l'encodeur mpeg4 impossible");
    else {
        avcodec_parameters_from_context(vs->codecpar, v);
        vs->time_base = v->time_base;
    }
    if (error.isEmpty() && withAudio) {
        as = avformat_new_stream(oc, nullptr);
        a = avcodec_alloc_context3(acodec);
        a->sample_rate = 48000;
        av_channel_layout_default(&a->ch_layout, 2);
        a->sample_fmt = AV_SAMPLE_FMT_FLTP;
        a->time_base = AVRational{1, 48000};
        a->bit_rate = 128000;
        if (oc->oformat->flags & AVFMT_GLOBALHEADER)
            a->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        if (avcodec_open2(a, acodec, nullptr) < 0)
            error = QStringLiteral("ouverture de l'encodeur aac impossible");
        else {
            avcodec_parameters_from_context(as->codecpar, a);
            as->time_base = a->time_base;
        }
    }
    if (error.isEmpty() && (avio_open(&oc->pb, path.constData(), AVIO_FLAG_WRITE) < 0 || avformat_write_header(oc, nullptr) < 0))
        error = QStringLiteral("écriture de %1 impossible").arg(file);
    if (error.isEmpty()) {
        AVPacket* pkt = av_packet_alloc();
        AVFrame* f = av_frame_alloc();
        const auto drain = [&](AVCodecContext* c, AVStream* st) {
            while (avcodec_receive_packet(c, pkt) == 0) {
                av_packet_rescale_ts(pkt, c->time_base, st->time_base);
                pkt->stream_index = st->index;
                av_interleaved_write_frame(oc, pkt);
            }
        };
        for (int i = 0; i < 25; ++i) {
            f->format = v->pix_fmt;
            f->width = v->width;
            f->height = v->height;
            av_frame_get_buffer(f, 0);
            for (int plane = 0; plane < 3; ++plane)
                for (int y = 0; y < (plane ? v->height / 2 : v->height); ++y)
                    std::fill_n(f->data[plane] + y * f->linesize[plane], plane ? v->width / 2 : v->width,
                                static_cast<uint8_t>(plane ? 128 : (i * 8) & 0xff));
            f->pts = i;
            avcodec_send_frame(v, f);
            drain(v, vs);
            av_frame_unref(f);
        }
        avcodec_send_frame(v, nullptr);
        drain(v, vs);
        if (a) {
            for (long pos = 0; pos < 48000; pos += a->frame_size) {
                f->nb_samples = a->frame_size;
                f->format = a->sample_fmt;
                av_channel_layout_copy(&f->ch_layout, &a->ch_layout);
                f->sample_rate = 48000;
                av_frame_get_buffer(f, 0);
                for (int ch = 0; ch < 2; ++ch)
                    for (int k = 0; k < a->frame_size; ++k)
                        reinterpret_cast<float*>(f->extended_data[ch])[k] =
                            0.2f * static_cast<float>(std::sin(2.0 * M_PI * 440.0 * double(pos + k) / 48000.0));
                f->pts = pos;
                avcodec_send_frame(a, f);
                drain(a, as);
                av_frame_unref(f);
            }
            avcodec_send_frame(a, nullptr);
            drain(a, as);
        }
        av_write_trailer(oc);
        av_frame_free(&f);
        av_packet_free(&pkt);
    }
    avcodec_free_context(&v);
    avcodec_free_context(&a);
    if (oc->pb)
        avio_closep(&oc->pb);
    avformat_free_context(oc);
    return error;
}

// Copie d'un MP3 avec une pochette d'album intégrée (image JPEG 16 × 16 dans l'étiquette ID3v2,
// flux « image attachée » pour FFmpeg) : les paquets audio sont recopiés tels quels.
inline QString writeMp3WithCover(const QString& source, const QString& file)
{
    // Image JPEG fabriquée par l'encodeur natif « mjpeg » (l'encodeur png demande zlib, absente
    // de notre FFmpeg).
    const AVCodec* pngCodec = avcodec_find_encoder_by_name("mjpeg");
    if (!pngCodec)
        return QStringLiteral("encodeur mjpeg indisponible");
    AVCodecContext* png = avcodec_alloc_context3(pngCodec);
    png->width = 16;
    png->height = 16;
    png->pix_fmt = AV_PIX_FMT_YUVJ420P;
    png->time_base = AVRational{1, 1};
    AVPacket* picture = av_packet_alloc();
    AVFrame* img = av_frame_alloc();
    QString error;
    if (avcodec_open2(png, pngCodec, nullptr) < 0)
        error = QStringLiteral("ouverture de l'encodeur mjpeg impossible");
    if (error.isEmpty()) {
        img->format = png->pix_fmt;
        img->width = 16;
        img->height = 16;
        av_frame_get_buffer(img, 0);
        for (int plane = 0; plane < 3; ++plane)
            for (int y = 0; y < (plane ? 8 : 16); ++y)
                std::fill_n(img->data[plane] + y * img->linesize[plane], plane ? 8 : 16,
                            static_cast<uint8_t>(plane ? 128 : y * 16));
        img->pts = 0;
        if (avcodec_send_frame(png, img) < 0 || avcodec_send_frame(png, nullptr) < 0 || avcodec_receive_packet(png, picture) < 0)
            error = QStringLiteral("encodage jpeg impossible");
    }
    AVFormatContext* in = nullptr;
    AVFormatContext* oc = nullptr;
    const QByteArray src = source.toUtf8(), dst = file.toUtf8();
    if (error.isEmpty() && (avformat_open_input(&in, src.constData(), nullptr, nullptr) < 0 || avformat_find_stream_info(in, nullptr) < 0))
        error = QStringLiteral("lecture de %1 impossible").arg(source);
    if (error.isEmpty() && avformat_alloc_output_context2(&oc, nullptr, "mp3", dst.constData()) < 0)
        error = QStringLiteral("format mp3 indisponible");
    int audioIndex = -1;
    if (error.isEmpty()) {
        audioIndex = av_find_best_stream(in, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
        AVStream* out = avformat_new_stream(oc, nullptr);
        avcodec_parameters_copy(out->codecpar, in->streams[audioIndex]->codecpar);
        out->time_base = in->streams[audioIndex]->time_base;
        AVStream* cover = avformat_new_stream(oc, nullptr);
        cover->codecpar->codec_type = AVMEDIA_TYPE_VIDEO;
        cover->codecpar->codec_id = AV_CODEC_ID_MJPEG;
        cover->codecpar->width = 16;
        cover->codecpar->height = 16;
        cover->disposition |= AV_DISPOSITION_ATTACHED_PIC;
        cover->time_base = AVRational{1, 90000};
        if (avio_open(&oc->pb, dst.constData(), AVIO_FLAG_WRITE) < 0 || avformat_write_header(oc, nullptr) < 0)
            error = QStringLiteral("écriture de %1 impossible").arg(file);
    }
    if (error.isEmpty()) {
        picture->stream_index = 1;
        picture->pts = picture->dts = 0;
        av_write_frame(oc, picture);
        AVPacket* pkt = av_packet_alloc();
        while (av_read_frame(in, pkt) >= 0) {
            if (pkt->stream_index == audioIndex) {
                av_packet_rescale_ts(pkt, in->streams[audioIndex]->time_base, oc->streams[0]->time_base);
                pkt->stream_index = 0;
                av_write_frame(oc, pkt);
            }
            av_packet_unref(pkt);
        }
        av_packet_free(&pkt);
        av_write_trailer(oc);
    }
    if (oc) {
        if (oc->pb)
            avio_closep(&oc->pb);
        avformat_free_context(oc);
    }
    avformat_close_input(&in);
    av_frame_free(&img);
    av_packet_free(&picture);
    avcodec_free_context(&png);
    return error;
}

} // namespace cueba::test
