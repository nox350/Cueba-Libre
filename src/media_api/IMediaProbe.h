#pragma once

// Sondage des fichiers médias en arrière-plan (bibliothèque multimédia, phase 3 étape 6a).
// L'interface ne décode jamais rien : elle demande, et reçoit le résultat plus tard.

#include "media_api/MediaTypes.h"

#include <QString>

#include <QStringList>

#include <functional>
#include <map>
#include <optional>

namespace cueba {

struct MediaFileInfo {
    enum class Status { Ready, Missing, Unreadable };
    // Genre reconnu par le contenu (jamais par l'extension) : une pochette d'album ne fait pas
    // d'un fichier audio une vidéo.
    enum class Kind { Unknown, Audio, Video, Image };
    QString path;
    Status status = Status::Unreadable;
    Kind kind = Kind::Unknown;
    bool hasCoverArt = false;
    bool durationPending = false;      // en-tête lu, décompte exact en cours
    std::optional<MediaTime> duration; // exacte (jamais estimée) ; vide si inconnue ou en cours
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
    // Examen d'un fichier (dépôt, « Choisir… ») : « done » est appelé dans le fil de sondage, une
    // fois, dès que l'en-tête est lu (genre, flux), même si le fichier était déjà connu. La durée
    // exacte suit par l'écouteur.
    virtual void inspect(const QString& path, std::function<void(const MediaFileInfo&)> done) = 0;
    // Recherche de fichiers par nom dans un dossier et ses sous-dossiers (reliaison de fichiers
    // manquants), dans le fil de sondage : « done » reçoit, pour chaque nom, tous les chemins trouvés.
    virtual void findFiles(const QString& folder, const QStringList& names,
                           std::function<void(std::map<QString, QStringList>)> done) = 0;
    // Extensions des formats lisibles (filtre de « Choisir… ») ; le contenu reste vérifié ensuite.
    virtual QStringList readableExtensions() const = 0;
};

} // namespace cueba
