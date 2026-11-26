#pragma once

#include "core/Id.h"

#include <QString>

namespace cueba {

// Sortie audio logique du projet (« Façade », « Retours »…). Rien de la machine n'y figure : le
// périphérique et le premier canal physique sont dans le patch de chaque machine (préférences).
inline constexpr int kMaxAudioChannels = 32; // comme le mixeur (audio/rt/Mixer.h, kMaxChannels)
struct AudioOutputDef {
    AudioOutputDefId id;      // immuable ; les cues désignent leur sortie par cet identifiant
    QString name;     // modifiable, unique dans le projet (majuscules et minuscules confondues)
    int channels = 2; // 1 … kMaxAudioChannels
    friend bool operator==(const AudioOutputDef&, const AudioOutputDef&) = default;
};
inline const QString kDefaultAudioOutputName = QStringLiteral("Principale");

} // namespace cueba
