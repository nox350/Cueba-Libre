#pragma once

// Lecture d'un fichier audio avec FFmpeg (LGPL) : décodage, conversion en float entrelacé à la
// fréquence du périphérique (swresample), zone [début, fin[ et boucles exactes à l'échantillon de
// la source. Jamais appelé depuis un thread temps réel : il alloue et lit le disque.

#include "core/Result.h"
#include "media_api/MediaTypes.h"
#include "rt/Mixer.h"

#include <QString>
#include <QStringList>

#include <memory>
#include <deque>
#include <optional>
#include <utility>
#include <vector>

namespace cueba::audio {

// Ce que FFmpeg sait réellement du fichier (aucune valeur inventée).
struct MediaInfo {
    QString path;
    QString format;      // démultiplexeur (« wav », « mp3 », « mov,mp4,m4a… »)
    QString codec;       // décodeur (« pcm_s16le », « aac »…)
    int sampleRate = 0;  // fréquence de la source
    int channels = 0;
    QStringList channelNames; // noms FFmpeg (« FL », « FR »…) ; vide si la disposition est inconnue
    std::optional<MediaTime> duration; // annoncée par le conteneur ; vide si inconnue
};

// Sonde un fichier : ouvre le conteneur et le flux audio, sans décoder tout le fichier.
Result<MediaInfo> probe(const QString& path);

// Durée exacte en trames de la source, par décodage complet (lent : à faire hors du chemin critique).
Result<std::int64_t> countFrames(const QString& path);

// Nombre exact de trames de la source, et comment il a été obtenu :
//  - lu dans l'en-tête pour les formats où il y est exact (PCM en WAV / AIFF / W64, FLAC avec le
//    nombre total d'échantillons de STREAMINFO), sans décoder ;
//  - sinon par décodage complet (MP3, AAC, Opus, Vorbis…), où l'en-tête n'est qu'une estimation.
// Flux présents dans un fichier, lus dans l'en-tête (sans décoder) : sert à reconnaître le genre
// de média par son contenu, jamais par son extension.
struct StreamsInfo {
    QString format;           // démultiplexeur
    bool hasAudio = false;
    bool hasVideo = false;    // vrai flux vidéo (une pochette d'album n'en est pas un)
    bool hasCoverArt = false; // image attachée (pochette) : ignorée
    bool isImage = false;     // image fixe (png, jpeg…)
};
Result<StreamsInfo> probeStreams(const QString& path);

// Extensions déclarées par les démultiplexeurs de notre FFmpeg (sans ceux des images fixes), en
// minuscules, triées, sans doublon : filtre de « Choisir… ». Rien n'est codé en dur ; le contenu
// reste vérifié après le choix.
QStringList readableExtensions();

// Nombre exact de trames lu dans l'en-tête, si le format l'y donne exactement (voir exactFrameCount) ;
// vide sinon (il faut alors un décompte complet).
Result<std::optional<std::int64_t>> headerFrameCount(const QString& path);

struct FrameCount {
    std::int64_t frames = 0;
    int sampleRate = 0;
    bool fromHeader = false;
};
Result<FrameCount> exactFrameCount(const QString& path);

class SourceReader {
public:
    SourceReader();
    ~SourceReader();
    SourceReader(const SourceReader&) = delete;
    SourceReader& operator=(const SourceReader&) = delete;

    // Ouvre le fichier et prépare la conversion vers outputRate (canaux conservés).
    // driftCorrection : le rééchantillonneur est toujours actif (même à fréquence égale), pour que
    // setRateRatio() puisse suivre la vitesse réelle d'une carte (synchronisation entre cartes).
    Result<MediaInfo> open(const QString& path, int outputRate, bool driftCorrection = false);
    // Synchronisation entre cartes : trames produites par trame « nominale » (1,00001 : 10 ppm de
    // trames en plus, pour une carte qui va 10 ppm trop vite). Sans effet sans driftCorrection.
    void setRateRatio(double ratio);
    double rateRatio() const { return m_ratio; }
    // Trames rendues depuis l'ouverture ou le dernier seek(), ramenées à la vitesse nominale :
    // d'après les trames de la source réellement converties (ce que le rééchantillonneur a fait,
    // pas ce qui lui a été demandé), moins celles converties mais pas encore rendues.
    double nominalEmitted() const
    {
        return m_convertedNominal - m_resamplerDelay - double(m_convertedOut - m_emitted) / m_ratio;
    }
    static constexpr double kMaxRatioDeviation = 0.001; // 1000 ppm : bien au-delà d'une vraie carte
    // Zone lue : [in, out[ (out vide : jusqu'à la fin réelle). loops : 1, n, ou 0 = infini.
    // À régler avant la première lecture, ou suivi d'un seek().
    void setRegion(MediaTime in, std::optional<MediaTime> out, int loops);
    // Repart de « position » (dans la zone), boucle en cours conservée.
    Result<void> seek(MediaTime position);
    // Passe en cours (0 = première), à régler avant seek() : un saut dans une cue en boucle garde
    // sa passe et le nombre de passes restantes (étape 6b).
    void setLoopIndex(int index) { m_loopIndex = index < 0 ? 0 : index; }
    // Fondu de fin (K46) : les « duration » dernières secondes de la lecture (fin de la zone, à la
    // dernière passe ; jamais en boucle infinie) baissent jusqu'au silence selon « curve ». Pour
    // cela, read() garde d'avance au moins cette durée de trames décodées, ce qui marche même
    // quand la durée du fichier n'est pas connue d'avance. Zone plus courte que le fondu : le
    // fondu commence en cours de route. 0 : aucun.
    void setEndFade(MediaTime duration, FadeCurve curve);

    // Écrit au plus « frames » trames entrelacées (channels() canaux) ; renvoie le nombre écrit.
    // 0 : fin de la lecture (dernière boucle terminée) ou erreur (voir error()).
    std::size_t read(float* destination, std::size_t frames);
    // Vrai quand la lecture est finie ET que read() a rendu jusqu'à la dernière trame (rien ne
    // reste en attente : l'appelant peut signaler la fin du flux sans rien perdre).
    bool finished() const { return m_finished && m_pendingPos == m_pending.size(); }
    const std::optional<Error>& error() const { return m_error; }
    int channels() const { return m_channels; }
    int outputRate() const { return m_outputRate; }
    int loopIndex() const { return m_loopIndex; } // boucle en cours (0 = première)
    // Début de chaque passe récente, en trames de sortie depuis l'ouverture ou le dernier seek()
    // (négatif après un seek : la passe a « commencé » avant la position atteinte). Exact au
    // délai du rééchantillonneur près (0 sans changement de fréquence). Les 16 dernières passes.
    const std::deque<std::pair<int, std::int64_t>>& passStarts() const { return m_passStarts; }

private:
    struct Impl;
    bool decodeMore();
    int seekStream(std::int64_t target);
    void endOfRegion();
    void applyEndFade();
    std::unique_ptr<Impl> d;
    std::vector<float> m_pending; // trames converties pas encore lues
    std::size_t m_pendingPos = 0;
    int m_channels = 0;
    int m_outputRate = 0;
    int m_loops = 1;
    int m_loopIndex = 0;
    std::int64_t m_emitted = 0; // trames rendues par read() depuis l'ouverture ou le dernier seek()
    bool m_driftCorrection = false;
    double m_ratio = 1.0;
    double m_ratioRemainder = 0.0; // fraction de trame pas encore compensée
    double m_convertedNominal = 0.0;  // trames de la source converties, en trames de sortie nominales
    std::int64_t m_convertedOut = 0; // trames produites par ces conversions
    double m_resamplerDelay = 0.0;   // trames de la source encore dans le rééchantillonneur (en trames de sortie)
    std::deque<std::pair<int, std::int64_t>> m_passStarts{{0, 0}};
    std::int64_t m_seekTarget = 0; // trames de la source antérieures à cette position écartées (positionnement)
    bool m_finished = false;
    std::size_t m_endFadeFrames = 0;
    FadeCurve m_endFadeCurve = FadeCurve::Linear;
    bool m_endFadeApplied = false;
    std::optional<Error> m_error;
};

} // namespace cueba::audio
