#include "model/BuiltinCueTypes.h"

#include "core/JsonUtil.h"
#include "model/Project.h"
#include "model/Validation.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QLocale>

#include <limits>

namespace cueba {

namespace {

Error paramError(const QString& type, const QString& detail)
{
    return Error{ErrorCode::ParseError, QStringLiteral("Paramètres de cue « %1 » invalides : %2").arg(type, detail)};
}

class MemoType final : public ICueType {
public:
    CueTypeId id() const override { return cuetype::Memo; }
    CueCategory category() const override { return CueCategory::Control; }
    QString displayName() const override { return QStringLiteral("Mémo"); }
    std::unique_ptr<CueParams> createParams() const override { return std::make_unique<MemoParams>(); }
    Result<std::unique_ptr<CueParams>> readParams(const QJsonObject&) const override
    {
        return std::unique_ptr<CueParams>(std::make_unique<MemoParams>());
    }
    QJsonObject writeParams(const CueParams&) const override { return {}; }
};

class WaitType final : public ICueType {
public:
    CueTypeId id() const override { return cuetype::Wait; }
    CueCategory category() const override { return CueCategory::Control; }
    QString displayName() const override { return QStringLiteral("Attente"); }
    std::unique_ptr<CueParams> createParams() const override { return std::make_unique<WaitParams>(); }
    Result<std::unique_ptr<CueParams>> readParams(const QJsonObject& json) const override
    {
        auto p = std::make_unique<WaitParams>();
        if (json.contains(u"duration")) {
            const auto d = jsonInteger(json.value(u"duration"));
            if (!d || *d < 0)
                return paramError(id(), QStringLiteral("« duration » doit être un entier positif (microsecondes)."));
            p->duration = Duration(*d);
        }
        return std::unique_ptr<CueParams>(std::move(p));
    }
    QJsonObject writeParams(const CueParams& params) const override
    {
        const auto& p = static_cast<const WaitParams&>(params);
        return QJsonObject{{QStringLiteral("duration"), static_cast<double>(p.duration.count())}};
    }
    void validate(const Cue& cue, const Project&, std::vector<ValidationIssue>& out) const override
    {
        if (const auto* p = cue.paramsAs<WaitParams>(); p && p->duration < Duration(0))
            out.push_back({cue.id(), IssueKind::InvalidParams, IssueSeverity::Error,
                           QStringLiteral("La cue « %1 » a une durée d'attente négative.").arg(cueLabel(cue))});
    }
};

class GroupType final : public ICueType {
public:
    CueTypeId id() const override { return cuetype::Group; }
    CueCategory category() const override { return CueCategory::Group; }
    QString displayName() const override { return QStringLiteral("Groupe"); }
    bool isContainer() const override { return true; }
    std::unique_ptr<CueParams> createParams() const override { return std::make_unique<GroupParams>(); }
    Result<std::unique_ptr<CueParams>> readParams(const QJsonObject& json) const override
    {
        auto p = std::make_unique<GroupParams>();
        const QString mode = json.value(u"mode").toString(QStringLiteral("sequential"));
        if (mode == u"sequential")
            p->mode = GroupMode::Sequential;
        else if (mode == u"parallel")
            p->mode = GroupMode::Parallel;
        else
            return paramError(id(), QStringLiteral("mode de groupe « %1 » non pris en charge.").arg(mode));
        if (json.contains(u"loop")) {
            const auto count = jsonInteger(json.value(u"loop").toObject().value(u"count"));
            if (!count || *count < 0 || *count > std::numeric_limits<int>::max())
                return paramError(id(), QStringLiteral("« loop.count » doit être un entier ≥ 0 (0 = infini)."));
            p->loop.count = static_cast<int>(*count);
        }
        return std::unique_ptr<CueParams>(std::move(p));
    }
    QJsonObject writeParams(const CueParams& params) const override
    {
        const auto& p = static_cast<const GroupParams&>(params);
        return QJsonObject{
            {QStringLiteral("mode"), p.mode == GroupMode::Sequential ? QStringLiteral("sequential") : QStringLiteral("parallel")},
            {QStringLiteral("loop"), QJsonObject{{QStringLiteral("count"), p.loop.count}}},
        };
    }
    void validate(const Cue& cue, const Project& project, std::vector<ValidationIssue>& out) const override
    {
        const auto* p = cue.paramsAs<GroupParams>();
        if (!p)
            return;
        if (p->loop.count < 0)
            out.push_back({cue.id(), IssueKind::InvalidParams, IssueSeverity::Error,
                           QStringLiteral("Le groupe « %1 » a un nombre de boucles négatif.").arg(cueLabel(cue))});
        if (p->mode != GroupMode::Parallel)
            return;
        // Dans un groupe parallèle, tous les enfants démarrent ensemble : leur continuation est
        // ignorée à l'exécution (sinon une cue serait lancée deux fois).
        for (const CueId& childId : cue.children()) {
            const Cue* child = project.findCue(childId);
            if (child && child->continueMode != ContinueMode::DoNotContinue)
                out.push_back({childId, IssueKind::IgnoredContinuation, IssueSeverity::Warning,
                               QStringLiteral("La continuation de la cue « %1 » est ignorée : elle est dans le groupe "
                                              "parallèle « %2 ».")
                                   .arg(cueLabel(*child), cueLabel(cue))});
        }
    }
};

template <typename P>
class TargetingType final : public ICueType {
public:
    TargetingType(CueTypeId id, QString name, bool triggers) : m_id(std::move(id)), m_name(std::move(name)), m_triggers(triggers) {}
    CueTypeId id() const override { return m_id; }
    CueCategory category() const override { return CueCategory::Control; }
    QString displayName() const override { return m_name; }
    bool usesTargets() const override { return true; }
    bool triggersTargets() const override { return m_triggers; }
    std::unique_ptr<CueParams> createParams() const override { return std::make_unique<P>(); }
    Result<std::unique_ptr<CueParams>> readParams(const QJsonObject&) const override
    {
        return std::unique_ptr<CueParams>(std::make_unique<P>());
    }
    QJsonObject writeParams(const CueParams&) const override { return {}; }

private:
    CueTypeId m_id;
    QString m_name;
    bool m_triggers;
};

Result<std::vector<AudioRoute>> routingFromJson(const QJsonValue& v)
{
    std::vector<AudioRoute> routing;
    if (v.isUndefined())
        return routing;
    if (!v.isArray())
        return Error{ErrorCode::ParseError, QStringLiteral("« routing » doit être une liste.")};
    for (const QJsonValue& item : v.toArray()) {
        const QJsonObject o = item.toObject();
        const auto from = jsonInteger(o.value(u"from"));
        const auto to = jsonInteger(o.value(u"to"));
        const QJsonValue gain = o.value(u"gain");
        if (!item.isObject() || !from || !to || !(gain.isDouble() || gain.isUndefined()) || *from < 1 || *to < 1 ||
            *from > kMaxAudioChannels || *to > kMaxAudioChannels)
            return Error{ErrorCode::ParseError,
                         QStringLiteral("point de routage invalide (« from » et « to » : canaux de 1 à %1, « gain » en dB).")
                             .arg(kMaxAudioChannels)};
        routing.push_back({static_cast<int>(*from), static_cast<int>(*to), gain.toDouble(0.0)});
    }
    return routing;
}

QString fadeShapeName(AudioFadeShape s)
{
    switch (s) {
    case AudioFadeShape::Linear: return QStringLiteral("linear");
    case AudioFadeShape::EqualPower: return QStringLiteral("equalPower");
    case AudioFadeShape::SCurve: return QStringLiteral("sCurve");
    }
    return QStringLiteral("equalPower");
}

class AudioType final : public ICueType {
public:
    CueTypeId id() const override { return cuetype::Audio; }
    CueCategory category() const override { return CueCategory::Media; }
    QString displayName() const override { return QStringLiteral("Audio"); }
    std::unique_ptr<CueParams> createParams() const override { return std::make_unique<AudioParams>(); }
    bool acceptsMedia(MediaKind kind) const override { return kind == MediaKind::Audio; }
    Result<void> assignMediaFile(Cue& cue, const QString& path) const override
    {
        cue.media = MediaRef{path, std::nullopt, std::nullopt};
        return {};
    }
    Result<std::unique_ptr<CueParams>> readParams(const QJsonObject& json) const override
    {
        auto p = std::make_unique<AudioParams>();
        // « file » (format 1) est repris par ProjectFormat dans la référence de média de la cue.
        const auto micros = [&](const char* key, Duration& target) -> bool {
            const QString k = QString::fromLatin1(key);
            if (!json.contains(k))
                return true;
            const auto v = jsonInteger(json.value(k));
            if (!v || *v < 0)
                return false;
            target = Duration(*v);
            return true;
        };
        if (!micros("in", p->in) || !micros("fadeIn", p->fadeIn) || !micros("fadeOut", p->fadeOut))
            return paramError(id(), QStringLiteral("« in », « fadeIn » et « fadeOut » sont des entiers positifs (microsecondes)."));
        if (json.contains(u"out")) {
            Duration out{0};
            if (!micros("out", out))
                return paramError(id(), QStringLiteral("« out » doit être un entier positif (microsecondes)."));
            p->out = out;
        }
        p->levelDb = json.value(u"level").toDouble(0.0);
        p->balance = json.value(u"balance").toDouble(0.0);
        if (json.contains(u"loops")) {
            const auto n = jsonInteger(json.value(u"loops"));
            if (!n || *n < 0 || *n > std::numeric_limits<int>::max())
                return paramError(id(), QStringLiteral("« loops » doit être un entier ≥ 0 (0 = infini)."));
            p->loop.count = static_cast<int>(*n);
        }
        const QString shape = json.value(u"fadeShape").toString(QStringLiteral("equalPower"));
        if (shape == u"linear")
            p->fadeShape = AudioFadeShape::Linear;
        else if (shape == u"equalPower")
            p->fadeShape = AudioFadeShape::EqualPower;
        else if (shape == u"sCurve")
            p->fadeShape = AudioFadeShape::SCurve;
        else
            return paramError(id(), QStringLiteral("forme de fondu « %1 » inconnue.").arg(shape));
        // Format 3 : identifiant de la sortie logique (les noms du format 2 sont convertis par
        // ProjectFormat avant cette lecture). Texte vide : aucune sortie.
        const QString output = json.value(u"output").toString();
        p->output = AudioOutputDefId::fromString(output);
        if (!output.isEmpty() && p->output.isNull())
            return paramError(id(), QStringLiteral("« output » doit être l'identifiant d'une sortie audio du projet."));
        auto routing = routingFromJson(json.value(u"routing"));
        if (!routing)
            return paramError(id(), routing.error().message);
        p->routing = std::move(routing).value();
        return std::unique_ptr<CueParams>(std::move(p));
    }
    QJsonObject writeParams(const CueParams& params) const override
    {
        const auto& p = static_cast<const AudioParams&>(params);
        QJsonObject o{{QStringLiteral("in"), static_cast<double>(p.in.count())},
                      {QStringLiteral("level"), p.levelDb},
                      {QStringLiteral("balance"), p.balance},
                      {QStringLiteral("loops"), p.loop.count},
                      {QStringLiteral("fadeIn"), static_cast<double>(p.fadeIn.count())},
                      {QStringLiteral("fadeOut"), static_cast<double>(p.fadeOut.count())},
                      {QStringLiteral("fadeShape"), fadeShapeName(p.fadeShape)},
                      {QStringLiteral("output"), p.output.isNull() ? QString() : p.output.toString()}};
        if (p.out)
            o.insert(QStringLiteral("out"), static_cast<double>(p.out->count()));
        if (!p.routing.empty()) {
            QJsonArray routing;
            for (const AudioRoute& r : p.routing)
                routing.append(QJsonObject{{QStringLiteral("from"), r.from}, {QStringLiteral("to"), r.to}, {QStringLiteral("gain"), r.gainDb}});
            o.insert(QStringLiteral("routing"), routing);
        }
        return o;
    }
    void prepareNewCue(Cue& cue, const Project& project) const override
    {
        if (auto* p = cue.paramsAs<AudioParams>(); p && p->output.isNull() && !project.audioOutputs().empty())
            p->output = project.audioOutputs().front().id;
    }
    std::vector<AudioOutputDefId> audioOutputsUsed(const CueParams& params) const override
    {
        const auto* p = dynamic_cast<const AudioParams*>(&params);
        return p && !p->output.isNull() ? std::vector<AudioOutputDefId>{p->output} : std::vector<AudioOutputDefId>{};
    }
    void remapAudioOutputs(CueParams& params, const std::map<AudioOutputDefId, AudioOutputDefId>& map) const override
    {
        if (auto* p = dynamic_cast<AudioParams*>(&params))
            if (const auto it = map.find(p->output); it != map.end())
                p->output = it->second;
    }
    // Contrôles sans accès au disque : un fichier absent est signalé à l'exécution.
    void validate(const Cue& cue, const Project& project, std::vector<ValidationIssue>& out) const override
    {
        const auto* p = cue.paramsAs<AudioParams>();
        if (!p)
            return;
        const auto issue = [&](const QString& message) {
            out.push_back({cue.id(), IssueKind::InvalidParams, IssueSeverity::Error, message});
        };
        if (mediaPath(cue).trimmed().isEmpty())
            issue(QStringLiteral("La cue « %1 » n'a pas de fichier audio.").arg(cueLabel(cue)));
        if (p->out && *p->out <= p->in)
            issue(QStringLiteral("La cue « %1 » a une fin de zone avant son début.").arg(cueLabel(cue)));
        if (p->loop.count < 0)
            issue(QStringLiteral("La cue « %1 » a un nombre de boucles négatif.").arg(cueLabel(cue)));
        if (p->balance < -1.0 || p->balance > 1.0)
            issue(QStringLiteral("La cue « %1 » a une balance hors de −1 … +1.").arg(cueLabel(cue)));
        const AudioOutputDef* output = project.findAudioOutput(p->output);
        if (p->output.isNull())
            issue(QStringLiteral("La cue « %1 » n'a pas de sortie audio.").arg(cueLabel(cue)));
        else if (!output)
            issue(QStringLiteral("La cue « %1 » vise une sortie audio qui n'existe pas dans le projet.").arg(cueLabel(cue)));
        else if (const QString problem = audioRoutingProblem(p->routing, output->channels); !problem.isEmpty())
            issue(QStringLiteral("La cue « %1 » : %2").arg(cueLabel(cue), problem));
    }
};

} // namespace

QString audioRoutingProblem(const std::vector<AudioRoute>& routing, int outputChannels)
{
    for (size_t i = 0; i < routing.size(); ++i) {
        const AudioRoute& r = routing[i];
        if (r.from < 1 || r.from > kMaxAudioChannels)
            return QStringLiteral("canal source %1 hors de 1 … %2.").arg(r.from).arg(kMaxAudioChannels);
        if (r.to < 1 || r.to > outputChannels)
            return QStringLiteral("canal de sortie %1 hors de 1 … %2 (nombre de canaux de la sortie).").arg(r.to).arg(outputChannels);
        if (!(r.gainDb >= kRouteGainMinDb && r.gainDb <= kRouteGainMaxDb)) // NaN refusé aussi
            return QStringLiteral("gain de %1 dB hors de %2 … +%3 dB (canal %4 → %5).")
                .arg(QLocale(QLocale::French).toString(r.gainDb, 'f', 1))
                .arg(QLocale(QLocale::French).toString(kRouteGainMinDb, 'f', 0))
                .arg(QLocale(QLocale::French).toString(kRouteGainMaxDb, 'f', 0))
                .arg(r.from)
                .arg(r.to);
        for (size_t j = 0; j < i; ++j)
            if (routing[j].from == r.from && routing[j].to == r.to)
                return QStringLiteral("le point canal %1 → %2 est donné deux fois.").arg(r.from).arg(r.to);
    }
    return {};
}

Result<void> registerBuiltinCueTypes(CueTypeRegistry& registry)
{
    std::unique_ptr<ICueType> types[] = {
        std::make_unique<MemoType>(),
        std::make_unique<WaitType>(),
        std::make_unique<GroupType>(),
        std::make_unique<TargetingType<StartParams>>(cuetype::Start, QStringLiteral("Démarrer"), true),
        std::make_unique<TargetingType<StopParams>>(cuetype::Stop, QStringLiteral("Arrêter"), false),
        std::make_unique<AudioType>(),
    };
    for (auto& t : types)
        if (auto r = registry.add(std::move(t)); !r)
            return r;
    return {};
}

std::shared_ptr<CueTypeRegistry> createBuiltinCueTypeRegistry()
{
    auto registry = std::make_shared<CueTypeRegistry>();
    if (auto r = registerBuiltinCueTypes(*registry); !r)
        qFatal("Enregistrement des types intégrés impossible : %s", qPrintable(r.error().message));
    return registry;
}

} // namespace cueba
