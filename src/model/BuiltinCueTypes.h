#pragma once

#include "model/CueType.h"

#include <memory>

namespace cueba {

namespace cuetype {
inline const CueTypeId Memo = QStringLiteral("memo");
inline const CueTypeId Wait = QStringLiteral("wait");
inline const CueTypeId Group = QStringLiteral("group");
inline const CueTypeId Start = QStringLiteral("start");
inline const CueTypeId Stop = QStringLiteral("stop");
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

// Registre contenant les types intégrés de la phase 1 (Memo, Wait, Groupe, Start, Stop).
std::shared_ptr<CueTypeRegistry> createBuiltinCueTypeRegistry();
Result<void> registerBuiltinCueTypes(CueTypeRegistry& registry);

} // namespace cueba
