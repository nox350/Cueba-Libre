#pragma once

#include "media_api/IPlaybackInstance.h"

#include <memory>
#include <vector>

namespace cueba {

// Périphérique audio tel que rapporté par le système. Toujours issu de l'énumération réelle du
// backend, jamais d'une liste codée en dur.
struct AudioDeviceInfo {
    QString persistentId; // fourni par le backend, aussi stable que celui-ci le permet
    QString name;
    QString backend;      // « pipewire », « jack », « alsa », « wasapi », « coreaudio »…
    int maxOutputChannels = 0;
    int maxInputChannels = 0;
    std::vector<int> sampleRates;
    std::vector<QString> channelNames; // vide si le backend ne les fournit pas
    bool connected = false;
    bool isDefault = false;
    // Carte physique qui porte cette sortie (PipeWire : « device.name » de la carte, par exemple
    // alsa_card.pci-0000_01_00.1), stable quand le port ou le profil change (K31). Vide : inconnue.
    QString card;
};

// Sortie logique du projet (« Façade », « Retours »…) reliée à un périphérique physique par la
// configuration machine.
struct AudioOutputId {
    QString value;
    friend bool operator==(const AudioOutputId&, const AudioOutputId&) = default;
};

// Un gain entre un canal source et un canal d'une sortie logique.
struct RoutingGain {
    int sourceChannel = 0;
    AudioOutputId output;
    int outputChannel = 0;
    double gainDb = 0.0;
};
using RoutingMatrix = std::vector<RoutingGain>;

// Correspondance sortie logique → périphérique et premier canal physique.
struct AudioPatchEntry {
    AudioOutputId output;
    QString devicePersistentId;
    int firstChannel = 0;
    int channelCount = 0;
    QString deviceName; // dernier nom lisible connu : désigne la sortie quand elle est absente (K42)
    friend bool operator==(const AudioPatchEntry&, const AudioPatchEntry&) = default;
};
using AudioPatch = std::vector<AudioPatchEntry>;

// Forme d'un fondu (l'implémentation est dans cueba_audio).
enum class FadeShape { Linear, EqualPower, SCurve };

struct AudioSourceSpec {
    CueId cue;
    MediaSource media;
    MediaTime in{0};
    std::optional<MediaTime> out; // vide : jusqu'à la fin réelle du média
    PlaybackLoop loop;
    AudioOutputId output;         // sortie logique visée quand routing est vide (vide : la première du patch)
    RoutingMatrix routing;        // vide : canaux de la source vers « output », dans l'ordre (mono : partout)
    double levelDb = 0.0;
    double balance = 0.0;         // −1 gauche … +1 droite (sources de 2 canaux ou plus)
    Duration fadeIn{0};
    Duration fadeOut{0};          // fondu d'un STOP en mode Fade sans durée explicite, et de la fin naturelle (dernière passe, K46)
    FadeShape fadeShape = FadeShape::EqualPower;
    // « Lancer à… » (étape 6b) : la lecture commence à cette position de la zone (à partir de
    // « in »), dans la passe startPass ; vide : au début de la zone.
    std::optional<MediaTime> startAt;
    int startPass = 0;
};

struct AudioDeviceDiagnostics {
    QString persistentId;
    int sampleRate = 0;
    int bufferFrames = 0;
    std::optional<Duration> reportedLatency; // vide si le backend ne la fournit pas
    // Compteurs réels depuis l'ouverture de la sortie (étape 8, mesure P2) :
    std::uint64_t renders = 0;        // appels de rendu du flux temps réel
    std::uint64_t lateRenders = 0;    // appels arrivés plus de 1,5 période après le précédent
    std::uint64_t voiceUnderruns = 0; // rendus où une voix n'avait pas assez d'échantillons (décodage en retard)
    double maxRenderLoad = 0.0;       // durée maximale d'un rendu / durée d'une période (0 … 1+)
    // Fréquence réellement consommée, d'après le compteur de trames et l'horloge monotone du
    // système depuis le premier rendu (vide : moins de 10 s de mesure). La différence entre deux
    // cartes donne leur dérive relative (N11).
    std::optional<double> measuredRate;
    Duration measuredOver{0};
};
struct AudioDiagnostics {
    std::vector<AudioDeviceDiagnostics> devices;
};

// Mesures pour les vumètres (étape 6a). peak : crête linéaire (1,0 = 0 dBFS) depuis la lecture
// précédente ; clips : nombre cumulé d'échantillons au-delà de 0 dBFS (ne décroît jamais : une
// hausse, même entre deux lectures, signale un écrêtage).
struct AudioMeter {
    float peak = 0.0f;
    std::uint64_t clips = 0;
};
struct AudioOutputMeters {
    QString deviceId;
    QString name;                      // nom lisible de la sortie
    std::vector<AudioMeter> channels;  // un par canal du périphérique (crête après le niveau général)
};
struct AudioCueMeter {
    InstanceId instance = 0;
    CueId cue;
    AudioMeter meter; // crête de la voix (après niveau, balance et fondu de la cue), tous canaux
};
struct AudioMeters {
    std::vector<AudioOutputMeters> outputs;
    std::vector<AudioCueMeter> cues;
};

// Lecture des mesures : un seul lecteur (l'interface), depuis n'importe quel thread. Les valeurs
// sont relevées par le moteur hors du thread temps réel, qui ne fait qu'écrire des atomiques.
class IAudioMeters {
public:
    virtual ~IAudioMeters() = default;
    virtual AudioMeters takeMeters() = 0; // les crêtes repartent de zéro après la lecture
};

// Moteur audio. Chaque périphérique ouvert a sa propre horloge matérielle : aucune
// synchronisation à l'échantillon près entre périphériques n'est supposée.
class IAudioEngine {
public:
    virtual ~IAudioEngine() = default;
    virtual std::vector<AudioDeviceInfo> devices() const = 0;
    virtual Result<void> applyPatch(const AudioPatch& patch) = 0;
    virtual Result<std::unique_ptr<IPlaybackInstance>> createInstance(const AudioSourceSpec& spec) = 0;
    virtual void setMasterLevel(double db) = 0;
    virtual void panic(Duration fade) = 0; // coupe toutes les instances audio
    virtual AudioDiagnostics diagnostics() const = 0;
    // Ordres groupés (K47). Ce que font les instances entre beginStartGroup() et le
    // endStartGroup() correspondant (imbrication permise) : départs, pauses, reprises, arrêts,
    // niveaux, est retenu puis appliqué d'un bloc par chaque sortie : sur une même sortie, deux
    // instances lancées au même instant partent au même échantillon, même si la sortie calcule
    // un tampon entre les deux start(). Aucune garantie entre sorties distinctes (horloges
    // matérielles indépendantes).
    virtual void beginStartGroup() = 0;
    virtual void endStartGroup() = 0;
    // Synchronisation entre cartes : retard à ajouter (ou retirer, si négatif) à celui que le
    // système annonce pour ce périphérique, mesuré par l'utilisateur. Gardé pour les ouvertures
    // suivantes. Sans effet avec une seule sortie ouverte.
    virtual void setLatencyCorrection(const QString& deviceId, Duration correction) = 0;
};

} // namespace cueba
