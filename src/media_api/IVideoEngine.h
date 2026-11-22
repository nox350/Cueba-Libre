#pragma once

#include "media_api/IAudioEngine.h"

#include <QPointF>
#include <QSizeF>

namespace cueba {

struct SurfaceIdTag {};
using SurfaceId = Id<SurfaceIdTag>;

// Placement d'une image dans une surface (coordonnées normalisées de la surface). Provisoire :
// sera figé en phase 4.
struct Placement {
    QPointF position{0.0, 0.0};
    QSizeF scale{1.0, 1.0};
    double rotationDegrees = 0.0;
};

struct VideoSourceSpec {
    CueId cue;
    MediaSource media;
    MediaTime in{0};
    std::optional<MediaTime> out;
    PlaybackLoop loop;
    SurfaceId surface;
    int layer = 0;
    double opacity = 1.0;
    Placement placement;
    std::optional<AudioSourceSpec> audio; // audio d'une cue audiovisuelle, joué par IAudioEngine
};

struct VideoInstanceDiagnostics {
    InstanceId instance = 0;
    std::uint64_t droppedFrames = 0;
    Duration decodeLag{0};
};
struct VideoDiagnostics {
    std::vector<VideoInstanceDiagnostics> instances;
};

// Moteur vidéo (maison FFmpeg + OpenGL, ou libmpv en repli : même interface). Le rythme de
// lecture est donné par l'horloge du média, jamais par l'interface.
class IVideoEngine {
public:
    virtual ~IVideoEngine() = default;
    virtual Result<std::unique_ptr<IPlaybackInstance>> createInstance(const VideoSourceSpec& spec) = 0;
    virtual void panic(Duration fade) = 0;
    virtual VideoDiagnostics diagnostics() const = 0;
};

} // namespace cueba
