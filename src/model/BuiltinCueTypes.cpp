#include "model/BuiltinCueTypes.h"

#include "core/JsonUtil.h"
#include "model/Project.h"
#include "model/Validation.h"

#include <QJsonValue>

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

} // namespace

Result<void> registerBuiltinCueTypes(CueTypeRegistry& registry)
{
    std::unique_ptr<ICueType> types[] = {
        std::make_unique<MemoType>(),
        std::make_unique<WaitType>(),
        std::make_unique<GroupType>(),
        std::make_unique<TargetingType<StartParams>>(cuetype::Start, QStringLiteral("Démarrer"), true),
        std::make_unique<TargetingType<StopParams>>(cuetype::Stop, QStringLiteral("Arrêter"), false),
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
