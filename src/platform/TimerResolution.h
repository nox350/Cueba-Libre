#pragma once

// Résolution des minuteurs du système (K36). Windows réveille par défaut les programmes toutes
// les 15,6 ms environ : un départ de cue pourrait y prendre jusqu'à ~15 ms de retard. Tant que cet
// objet existe, Windows est prié de réveiller à 1 ms près (timeBeginPeriod(1)), y compris quand
// la fenêtre est réduite ou masquée (Windows 11 l'ignore sinon). Linux et macOS : sans effet
// (leurs minuteurs sont déjà précis à la milliseconde ou mieux).

namespace cueba {

class TimerResolution {
public:
    TimerResolution();
    ~TimerResolution();
    TimerResolution(const TimerResolution&) = delete;
    TimerResolution& operator=(const TimerResolution&) = delete;

    bool granted() const { return m_granted; } // Windows : timeBeginPeriod accepté ; ailleurs : vrai

private:
    bool m_granted = false;
};

} // namespace cueba
