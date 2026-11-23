#pragma once

#include "core/Clock.h"
#include "core/Id.h"
#include "model/CueNumber.h"
#include "model/CueParams.h"

#include <QDateTime>
#include <QString>

#include <memory>
#include <optional>
#include <vector>

namespace cueba {

using CueTypeId = QString;

enum class CueColor { None, Red, Orange, Yellow, Green, Blue, Purple };
QString toString(CueColor color);
std::optional<CueColor> cueColorFromString(QStringView text);

// Enchaînement après la cue. L'exécution d'AutoContinue / AutoFollow est prévue en phase 7.
enum class ContinueMode { DoNotContinue, AutoContinue, AutoFollow };
QString toString(ContinueMode mode);
std::optional<ContinueMode> continueModeFromString(QStringView text);

// Référence de média. Le chemin est absolu en mémoire ; le format de projet le rend
// relatif au dossier du projet lorsque c'est possible.
struct MediaRef {
    QString path;
    std::optional<qint64> size;
    std::optional<QDateTime> modified;
    friend bool operator==(const MediaRef&, const MediaRef&) = default;
};

class Cue {
public:
    // params ne doit pas être nul.
    Cue(CueId id, CueTypeId type, std::unique_ptr<CueParams> params);
    Cue(const Cue& other);
    Cue& operator=(const Cue& other);
    Cue(Cue&&) noexcept = default;
    Cue& operator=(Cue&&) noexcept = default;

    CueId id() const { return m_id; }
    const CueTypeId& type() const { return m_type; }
    // Enfants (groupes) ; modifiés uniquement par ModelMutator.
    const std::vector<CueId>& children() const { return m_children; }

    const CueParams& params() const { return *m_params; }
    CueParams& params() { return *m_params; }
    void setParams(std::unique_ptr<CueParams> params);
    // Copie de toutes les propriétés sous un autre identifiant, sans les enfants (copier-coller).
    Cue withId(CueId id) const;
    template <typename P> const P* paramsAs() const { return dynamic_cast<const P*>(m_params.get()); }
    template <typename P> P* paramsAs() { return dynamic_cast<P*>(m_params.get()); }

    CueNumber number;
    QString name;
    CueColor color = CueColor::None;
    QString description;
    QString notes;
    bool enabled = true;
    std::optional<MediaRef> media;
    std::vector<CueId> targets;
    Duration preWait{0};
    Duration postWait{0};
    ContinueMode continueMode = ContinueMode::DoNotContinue;

    friend bool operator==(const Cue& a, const Cue& b);

private:
    friend class ModelMutator;
    CueId m_id;
    CueTypeId m_type;
    std::unique_ptr<CueParams> m_params;
    std::vector<CueId> m_children;
};

// Libellé lisible d'une cue pour les messages : « 1.2 Nom », « Nom », « 1.2 » ou « (sans nom) ».
QString cueLabel(const Cue& cue);
// Chemin absolu du média de la cue (vide : aucun). Dans le fichier du projet, il est écrit relatif
// au dossier du projet quand le média s'y trouve (voir ProjectFormat).
inline QString mediaPath(const Cue& cue) { return cue.media ? cue.media->path : QString(); }

} // namespace cueba
