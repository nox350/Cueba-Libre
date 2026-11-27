#pragma once

#include "core/Clock.h"

#include <QWidget>

#include <optional>

namespace cueba::ui {

// Barre de progression de la cible du transport, qui sert aussi à s'y déplacer (étape 6b) : clic
// ou glissement, le saut n'a lieu qu'au relâchement (un seul saut) ; une infobulle montre le temps
// visé pendant le glissement ; Échap pendant le glissement l'annule (et ne fait rien d'autre :
// « Tout arrêter » n'est pas déclenché). Elle ne sait rien du moteur : elle émet seekRequested.
class SeekBar : public QWidget {
    Q_OBJECT
public:
    explicit SeekBar(QWidget* parent = nullptr);

    void setFraction(double fraction); // négatif : inconnue (barre vide)
    double fraction() const { return m_fraction; }
    void setColor(unsigned rgb);
    // Déplacement possible : longueur de la passe en cours (de 0 au Début à la Fin). Vide : la
    // barre ne fait qu'afficher.
    void setSeekLength(std::optional<Duration> length);
    // Verrou (Mode Spectacle, préférence) : la barre ne répond pas.
    void setLocked(bool locked);
    bool isLocked() const { return m_locked; }
    bool isSeekable() const { return m_length.has_value() && !m_locked && isEnabled(); }
    bool isDragging() const { return m_dragging; }

    QSize sizeHint() const override { return {200, 14}; }

signals:
    void seekStarted(); // début d'un geste (la cible est notée à ce moment)
    void seekRequested(cueba::Duration position);
    void seekCancelled();
    void lockedClick(); // clic sur la barre verrouillée (rien n'est fait ; noté au journal)

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool event(QEvent* event) override;

private:
    Duration positionAt(int x) const;
    void showTip(const QPoint& global);
    void cancel();

    double m_fraction = -1.0;
    unsigned m_color = 0;
    std::optional<Duration> m_length;
    bool m_locked = false;
    bool m_dragging = false;
    int m_dragX = 0;
};

} // namespace cueba::ui
