#pragma once

// Vumètres (étape 6a) : crêtemètre en dBFS de −60 à 0, crête maintenue, témoin d'écrêtage
// persistant jusqu'à sa réinitialisation. C'est un indicateur de crête (montée instantanée,
// retombée réglée), pas un VU-mètre à intégration ni une mesure RMS ou LUFS.

#include <QWidget>

#include <cstdint>
#include <optional>

namespace cueba::ui {

struct MeterReading {
    double levelDb = -60.0; // niveau affiché (crête avec retombée)
    double holdDb = -60.0;  // crête maintenue
    bool clipped = false;   // témoin d'écrêtage (reste allumé jusqu'à resetClip)
    friend bool operator==(const MeterReading&, const MeterReading&) = default;
};

// Logique d'affichage, sans widget (testée seule).
class PeakMeter {
public:
    static constexpr double kFloorDb = -60.0;
    static constexpr double kHoldSeconds = 1.5;
    static constexpr double kFallDbPerSecond = 20.0;

    static double toDb(float linearPeak); // 1,0 → 0 dBFS ; plancher −60

    // peak : crête linéaire depuis le relevé précédent ; clips : compteur cumulé d'écrêtages
    // (une hausse allume le témoin, même si la crête du relevé est sous 0 dBFS) ; dt : secondes
    // écoulées depuis le relevé précédent.
    void feed(float peak, std::uint64_t clips, double dt);
    void resetClip() { m_reading.clipped = false; }
    const MeterReading& reading() const { return m_reading; }
    bool atRest() const { return m_reading.levelDb <= kFloorDb && m_reading.holdDb <= kFloorDb; }

private:
    MeterReading m_reading;
    double m_holdAge = 0.0;
    std::uint64_t m_lastClips = 0;
};

// Barre de vumètre : verticale (sorties) ou horizontale (cible, liste). Un clic sur le témoin
// d'écrêtage demande la réinitialisation (clipResetRequested).
class LevelMeter : public QWidget {
    Q_OBJECT
public:
    explicit LevelMeter(Qt::Orientation orientation, QWidget* parent = nullptr);
    void setReading(const std::optional<MeterReading>& reading); // vide : rien à mesurer (grisé)
    const std::optional<MeterReading>& reading() const { return m_reading; }
    QSize sizeHint() const override;

    // Dessin partagé avec la liste des cues (délégué).
    static void paintMeter(QPainter& painter, const QRect& rect, Qt::Orientation orientation,
                           const std::optional<MeterReading>& reading);

signals:
    void clipResetRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    Qt::Orientation m_orientation;
    std::optional<MeterReading> m_reading;
};

} // namespace cueba::ui
