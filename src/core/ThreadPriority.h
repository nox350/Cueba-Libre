#pragma once

// Priorité basse pour un fil de travail de fond (examen des médias, regroupement), afin qu'il ne
// gêne jamais la lecture. Un seul endroit pour les appels propres à chaque système.

namespace cueba {

enum class DiskPriority { Unchanged, Low };

// S'applique au seul fil appelant.
// Linux : nice 10 pour ce fil ; avec DiskPriority::Low, classe disque « best effort » niveau 7
// (pas la classe « idle », qui pourrait ne jamais avancer pendant une lecture continue).
// Windows : THREAD_PRIORITY_BELOW_NORMAL ; avec DiskPriority::Low, mode « arrière-plan » du fil
// (THREAD_MODE_BACKGROUND_BEGIN), qui baisse aussi ses priorités disque et mémoire.
// macOS : classe de qualité de service « utility » (processeur et disque ralentis ensemble).
void lowerCurrentThreadPriority(DiskPriority disk);

} // namespace cueba
