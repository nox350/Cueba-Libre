#pragma once

// Temps affichés pendant la lecture (étape 6a) : durée réelle d'une cue, temps écoulé et restant,
// passage en cours. Règles communes à la liste et au panneau des commandes. Rien n'est inventé :
// sans durée réelle sondée, le restant est « inconnu ».

#include "core/Clock.h"
#include "media_api/IMediaProbe.h"
#include "model/BuiltinCueTypes.h"

#include <QString>

#include <optional>

namespace cueba::ui {

// « mm:ss.t » (dixième de seconde, arrondi vers le bas) ; « h:mm:ss.t » à partir d'une heure.
QString formatClock(Duration d);

// Longueur d'une passe de la cue : zone [début, fin[ bornée par la durée réelle du fichier.
// Vide si le fichier n'est pas (encore) sondé ou n'est pas lisible.
std::optional<Duration> passLength(const AudioParams& params, const std::optional<MediaFileInfo>& info);

// Colonne « Durée » d'une cue Audio : « 01:23.4 », « 3 × 01:23.4 », « ∞ (passe de 01:23.4) »,
// « sondage… », « fichier introuvable », « illisible », « inconnue ».
QString audioDurationText(const QString& file, const AudioParams& params, const std::optional<MediaFileInfo>& info,
                          bool probing);

struct PlaybackTimes {
    Duration elapsed{0};                 // depuis le début (boucle infinie : dans la passe en cours)
    std::optional<Duration> remaining;   // vide : inconnu
    std::optional<Duration> total;       // vide : inconnu (ou infini)
    int pass = 1;                        // passage en cours (à partir de 1)
    int passes = 1;                      // 0 : infini
    double fraction = -1.0;              // 0 … 1 ; négatif : inconnu
    QString text() const;                // « 01:23.4 / −00:45.1 · passage 2/∞ »
};

// Règle : n lectures (n ≥ 1) → temps total de toutes les passes ; infini → temps de la passe en
// cours. snapshot.position est la position dans la passe réellement jouée (moteur audio).
PlaybackTimes playbackTimes(const AudioParams& params, std::optional<Duration> pass, const PlaybackSnapshot& snapshot);

} // namespace cueba::ui
