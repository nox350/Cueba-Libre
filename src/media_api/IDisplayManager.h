#pragma once

#include "media_api/IVideoEngine.h"

#include <QRect>
#include <QRectF>
#include <QSize>

namespace cueba {

struct OutputIdTag {};
using OutputId = Id<OutputIdTag>;
struct PreviewIdTag {};
using PreviewId = Id<PreviewIdTag>;

// Écran tel que rapporté par le système (QScreen), jamais codé en dur.
struct ScreenInfo {
    QString persistentId; // dérivé de l'EDID (fabricant, modèle, numéro de série) et du connecteur
    QString systemName;   // « DP-4 »
    QString customName;   // nom donné par l'opérateur (configuration machine)
    QRect geometry;
    std::optional<double> refreshHz;
    bool connected = false;
    bool hostsControlUi = false;
};

// Surface : zone de composition, indépendante des écrans. Nombre non borné.
struct SurfaceConfig {
    SurfaceId id;
    QString name;
    QSize resolution;
};

// Transformation propre à une sortie. Provisoire : sera figée en phase 4.
struct OutputTransform {
    QRectF crop{0.0, 0.0, 1.0, 1.0}; // partie de la surface affichée (coordonnées normalisées)
    double rotationDegrees = 0.0;
    bool keepAspectRatio = true;
};

// Une sortie : une surface affichée en plein écran sur un écran. Une surface peut alimenter
// plusieurs sorties (duplication).
struct OutputConfig {
    QString screenPersistentId;
    SurfaceId surface;
    OutputTransform transform;
    QSize resolution;
};

class IDisplayManager {
public:
    virtual ~IDisplayManager() = default;
    virtual std::vector<ScreenInfo> screens() const = 0;
    virtual Subscription onScreensChanged(std::function<void()> handler) = 0;
    virtual Result<void> configureSurface(const SurfaceConfig& config) = 0;
    // Refuse l'écran qui porte l'interface de régie, sauf confirmation explicite.
    virtual Result<OutputId> openOutput(const OutputConfig& config, bool allowControlScreen = false) = 0;
    virtual void closeOutput(OutputId output) = 0; // sans interrompre la lecture
    virtual Result<void> reopenOutput(OutputId output) = 0;
    // Prévisualisation : rendu séparé, jamais la sortie réelle.
    virtual Result<PreviewId> openPreview(SurfaceId surface) = 0;
    virtual void closePreview(PreviewId preview) = 0;
    // Répétition : les sorties réelles restent inactives.
    virtual void setRehearsal(bool rehearsal) = 0;
};

} // namespace cueba
