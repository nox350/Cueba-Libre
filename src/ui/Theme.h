#pragma once

class QApplication;

namespace cueba::ui {

// Couleurs de l'identité de Cueba - Libre (originales). L'accent cyan sert à l'exploitation
// normale ; l'orange foncé est réservé au Mode Spectacle et à PANIC.
namespace theme {
inline constexpr unsigned kWindow = 0x1d1f24;
inline constexpr unsigned kBase = 0x15171b;
inline constexpr unsigned kAlternate = 0x1b1d22;
inline constexpr unsigned kText = 0xe4e6eb;
inline constexpr unsigned kMuted = 0x8b919c;
inline constexpr unsigned kAccent = 0x0891b2;     // sélection, GO
inline constexpr unsigned kShow = 0xc2410c;       // Mode Spectacle, PANIC
inline constexpr unsigned kRunning = 0x2ea043;    // cue en cours
inline constexpr unsigned kWaiting = 0xe6a014;    // pré/post-attente
inline constexpr unsigned kFailure = 0xdc3c3c;    // échec
} // namespace theme

// Style Fusion et palette sombre, pour toute l'application.
void applyTheme(QApplication& app);

} // namespace cueba::ui
