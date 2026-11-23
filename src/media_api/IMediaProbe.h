#pragma once

// Sondage des fichiers médias en arrière-plan (bibliothèque multimédia, phase 3 étape 6a).
// L'interface ne décode jamais rien : elle demande, et reçoit le résultat plus tard.

#include "media_api/MediaTypes.h"

#include <QString>

#include <functional>
#include <optional>

namespace cueba {

struct MediaFileInfo {
    enum class Status { Ready, Missing, Unreadable };
    QString path;
    Status status = Status::Unreadable;
    std::optional<MediaTime> duration; // exacte (jamais estimée) ; vide si inconnue
    bool durationFromHeader = false;   // lue dans l'en-tête (WAV, AIFF, FLAC) plutôt que décomptée
    int sampleRate = 0;
    int channels = 0;
    QString codec;
    QString error; // message en français si Missing ou Unreadable
};

class IMediaProbe {
public:
    virtual ~IMediaProbe() = default;
    // Demande (ou redemande) le sondage d'un fichier ; rend la main aussitôt. Un fichier inchangé
    // (même taille, même date de modification) n'est pas relu.
    virtual void request(const QString& path) = 0;
    // Dernier résultat connu ; vide tant que le fichier n'a pas été sondé.
    virtual std::optional<MediaFileInfo> cached(const QString& path) const = 0;
    // Appelé depuis le fil de sondage à chaque résultat nouveau ou changé (nul : plus d'appel).
    virtual void setListener(std::function<void(const MediaFileInfo&)> listener) = 0;
};

} // namespace cueba
