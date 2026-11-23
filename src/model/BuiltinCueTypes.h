#pragma once

#include "model/CueType.h"

#include <memory>
#include <optional>

namespace cueba {

namespace cuetype {
inline const CueTypeId Memo = QStringLiteral("memo");
inline const CueTypeId Wait = QStringLiteral("wait");
inline const CueTypeId Group = QStringLiteral("group");
inline const CueTypeId Start = QStringLiteral("start");
inline const CueTypeId Stop = QStringLiteral("stop");
inline const CueTypeId Audio = QStringLiteral("audio");
} // namespace cuetype

struct MemoParams final : CueParamsBase<MemoParams> {
    friend bool operator==(const MemoParams&, const MemoParams&) = default;
};

struct WaitParams final : CueParamsBase<WaitParams> {
    Duration duration{0};
    friend bool operator==(const WaitParams&, const WaitParams&) = default;
};

// Types de groupe pris en charge. Timeline et Manuel sont prévus (phase 7) et ne sont
// volontairement pas déclarés tant qu'ils ne sont pas exécutables.
enum class GroupMode { Sequential, Parallel };

// Nombre de passages : 1 = une fois, n > 1 = n fois, 0 = infini.
struct LoopConfig {
    int count = 1;
    bool isInfinite() const { return count == 0; }
    friend bool operator==(const LoopConfig&, const LoopConfig&) = default;
};

struct GroupParams final : CueParamsBase<GroupParams> {
    GroupMode mode = GroupMode::Sequential;
    LoopConfig loop;
    friend bool operator==(const GroupParams&, const GroupParams&) = default;
};

struct StartParams final : CueParamsBase<StartParams> {
    friend bool operator==(const StartParams&, const StartParams&) = default;
};

struct StopParams final : CueParamsBase<StopParams> {
    friend bool operator==(const StopParams&, const StopParams&) = default;
};

// Forme d'un fondu (cue Audio).
enum class AudioFadeShape { Linear, EqualPower, SCurve };

// Cue Audio (phase 3). Durées et positions en microsecondes ; niveau en dB.
struct AudioParams final : CueParamsBase<AudioParams> {
    // Le fichier lu est la référence de média de la cue (Cue::media, mediaPath()) depuis le format 2.
    Duration in{0};                  // début de la zone lue
    std::optional<Duration> out;     // fin de la zone (exclue) ; vide : fin réelle du fichier
    double levelDb = 0.0;
    double balance = 0.0;            // −1 gauche … +1 droite
    LoopConfig loop;                 // 1, n, ou 0 = infini
    Duration fadeIn{0};
    Duration fadeOut{0};             // fondu appliqué par STOP et Tout arrêter
    AudioFadeShape fadeShape = AudioFadeShape::EqualPower;
    QString output = QStringLiteral("Principale"); // sortie logique
    friend bool operator==(const AudioParams&, const AudioParams&) = default;
};

// Registre contenant les types intégrés (Memo, Wait, Groupe, Start, Stop, et Audio depuis la phase 3).
std::shared_ptr<CueTypeRegistry> createBuiltinCueTypeRegistry();
Result<void> registerBuiltinCueTypes(CueTypeRegistry& registry);

} // namespace cueba
