#include "CueTreeModel.h"

#include <QFileInfo>

#include "CueIcons.h"
#include "PlaybackText.h"
#include "Theme.h"
#include "TimeText.h"
#include "commands/CueCommands.h"
#include "model/BuiltinCueTypes.h"
#include "model/Continuation.h"

#include "project/ProjectFormat.h"

#include <QAbstractProxyModel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QUuid>

#include <algorithm>
#include <QBrush>
#include <QColor>
#include <QComboBox>
#include <QApplication>
#include <QPainter>
#include <QLineEdit>
#include <QRegularExpression>

namespace cueba::ui {

QString groupModeText(GroupMode mode)
{
    return mode == GroupMode::Parallel ? QStringLiteral("Parallèle") : QStringLiteral("Séquentiel");
}

CueTreeModel::CueTreeModel(CommandDispatcher& dispatcher, QObject* parent)
    : QAbstractItemModel(parent), m_dispatcher(dispatcher),
      m_dragToken(QUuid::createUuid().toString(QUuid::WithoutBraces).toLatin1())
{
    connect(&m_dispatcher, &CommandDispatcher::projectChanged, this, &CueTreeModel::rebuild);
    rebuild();
}

void CueTreeModel::rebuild()
{
    beginResetModel();
    m_project = m_dispatcher.snapshot();
    m_nodes.clear();
    m_byCue.clear();
    m_root.children.clear();
    m_issues.clear();
    for (ValidationIssue& issue : validateProject(*m_project))
        m_issues[issue.cue].push_back(std::move(issue));

    auto addNode = [this](Node* parent, const CueList* list, const Cue* cue) {
        auto node = std::make_unique<Node>();
        node->list = list;
        node->cue = cue;
        node->parent = parent;
        node->row = static_cast<int>(parent->children.size());
        parent->children.push_back(node.get());
        if (cue)
            m_byCue.emplace(cue->id(), node.get());
        m_nodes.push_back(std::move(node));
        return parent->children.back();
    };
    // Parcours itératif (profondeur d'imbrication non bornée).
    for (const CueList& list : m_project->cueLists()) {
        Node* listNode = addNode(&m_root, &list, nullptr);
        std::vector<std::pair<Node*, const std::vector<CueId>*>> stack{{listNode, &list.children}};
        while (!stack.empty()) {
            auto [parent, ids] = stack.back();
            stack.pop_back();
            for (const CueId& id : *ids) {
                const Cue* cue = m_project->findCue(id);
                if (!cue)
                    continue;
                Node* node = addNode(parent, &list, cue);
                if (!cue->children().empty())
                    stack.emplace_back(node, &cue->children());
            }
        }
    }
    endResetModel();
}

CueTreeModel::Node* CueTreeModel::nodeAt(const QModelIndex& index) const
{
    return index.isValid() ? static_cast<Node*>(index.internalPointer()) : const_cast<Node*>(&m_root);
}

CueId CueTreeModel::cueAt(const QModelIndex& index) const
{
    const Node* n = index.isValid() ? nodeAt(index) : nullptr;
    return n && n->cue ? n->cue->id() : CueId();
}

CueListId CueTreeModel::listAt(const QModelIndex& index) const
{
    const Node* n = index.isValid() ? nodeAt(index) : nullptr;
    return n && n->list ? n->list->id : CueListId();
}

QModelIndex CueTreeModel::indexOf(CueId cue, int column) const
{
    const auto it = m_byCue.find(cue);
    return it == m_byCue.end() ? QModelIndex() : createIndex(it->second->row, column, it->second);
}

void CueTreeModel::setEngineStatus(const EngineStatus& status)
{
    std::vector<CueId> changed;
    for (const auto& [cue, state] : status.active) {
        const auto old = m_status.active.find(cue);
        if (old == m_status.active.end() || old->second != state)
            changed.push_back(cue);
    }
    for (const auto& [cue, state] : m_status.active)
        if (!status.active.count(cue))
            changed.push_back(cue);
    const CueId oldPlayhead = m_status.playhead;
    m_status = status;
    if (oldPlayhead != status.playhead) {
        refreshCell(oldPlayhead, Number, {Qt::DecorationRole});
        refreshCell(status.playhead, Number, {Qt::DecorationRole});
    }
    // Seuls le fond de la ligne et la colonne État changent. Ne jamais signaler les autres
    // colonnes : Qt rechargerait un éditeur ouvert et effacerait la saisie en cours.
    for (const CueId& cue : changed) {
        const QModelIndex first = indexOf(cue, 0);
        if (!first.isValid())
            continue;
        const QModelIndex state = indexOf(cue, State);
        emit dataChanged(state, state, {Qt::DisplayRole, Qt::BackgroundRole});
        for (int column = 0; column < ColumnCount; ++column)
            if (column != State) {
                const QModelIndex cell = indexOf(cue, column);
                emit dataChanged(cell, cell, {Qt::BackgroundRole});
            }
    }
}

void CueTreeModel::setProbing(bool probing)
{
    m_probing = probing;
}

void CueTreeModel::setMediaInfo(const MediaFileInfo& info)
{
    m_media[info.path] = info;
    // Seules les cellules concernées changent (Durée ; État pour le restant).
    for (const auto& [id, node] : m_byCue)
        if (node->cue->paramsAs<AudioParams>() && mediaPath(*node->cue) == info.path) {
            refreshCell(id, Length, {Qt::DisplayRole, Qt::ToolTipRole});
            refreshCell(id, State, {Qt::DisplayRole, Qt::ToolTipRole, Qt::ForegroundRole, TimesRole, ProgressRole});
        }
}

void CueTreeModel::setOutputProblems(std::map<AudioOutputDefId, OutputProblem> problems)
{
    const auto before = std::move(m_outputProblems);
    m_outputProblems = std::move(problems);
    for (const auto& [id, node] : m_byCue)
        if (const auto* a = node->cue->paramsAs<AudioParams>(); a && (before.count(a->output) || m_outputProblems.count(a->output)))
            refreshCell(id, State, {Qt::DisplayRole, Qt::ToolTipRole, Qt::ForegroundRole});
}

const CueTreeModel::OutputProblem* CueTreeModel::outputProblem(const Cue& cue) const
{
    const auto* a = cue.paramsAs<AudioParams>();
    if (!a)
        return nullptr;
    const auto it = m_outputProblems.find(a->output);
    return it == m_outputProblems.end() ? nullptr : &it->second;
}

std::optional<MediaFileInfo> CueTreeModel::mediaInfo(const QString& path) const
{
    const auto it = m_media.find(path);
    return it == m_media.end() ? std::nullopt : std::optional<MediaFileInfo>(it->second);
}

void CueTreeModel::setPlayback(std::unordered_map<CueId, PlaybackSnapshot> playback)
{
    std::vector<CueId> changed;
    for (const auto& [cue, snap] : playback) {
        const auto old = m_playback.find(cue);
        if (old == m_playback.end() || old->second.position != snap.position || old->second.loopIndex != snap.loopIndex
            || old->second.state != snap.state)
            changed.push_back(cue);
    }
    for (const auto& [cue, snap] : m_playback)
        if (!playback.count(cue))
            changed.push_back(cue);
    m_playback = std::move(playback);
    // Jamais DisplayRole ni EditRole : un éditeur ouvert garderait sa saisie (voir setEngineStatus).
    for (const CueId& cue : changed)
        refreshCell(cue, State, {TimesRole, ProgressRole, Qt::ToolTipRole});
}

void CueTreeModel::setCueMeters(std::unordered_map<CueId, MeterReading> meters)
{
    std::vector<CueId> changed;
    for (const auto& [cue, reading] : meters)
        if (const auto old = m_meters.find(cue); old == m_meters.end() || !(old->second == reading))
            changed.push_back(cue);
    for (const auto& [cue, reading] : m_meters)
        if (!meters.count(cue))
            changed.push_back(cue);
    m_meters = std::move(meters);
    for (const CueId& cue : changed)
        refreshCell(cue, Meter, {MeterLevelRole, MeterHoldRole, MeterClipRole, Qt::ToolTipRole});
}

void CueTreeModel::setTarget(CueId cue)
{
    if (cue == m_target)
        return;
    const CueId old = m_target;
    m_target = cue;
    for (const CueId& id : {old, cue})
        if (const QModelIndex first = indexOf(id, 0); first.isValid())
            emit dataChanged(first, indexOf(id, ColumnCount - 1), {TargetRole, Qt::FontRole});
}

void CueTreeModel::refreshCell(CueId cue, int column, const QList<int>& roles)
{
    if (const QModelIndex cell = indexOf(cue, column); cell.isValid())
        emit dataChanged(cell, cell, roles);
}

void CueTreeModel::noteEvent(const EngineEvent& event)
{
    if (event.cue.isNull())
        return;
    switch (event.type) {
    case EngineEvent::Type::PreWaitStarted:
    case EngineEvent::Type::Started: m_outcomes.erase(event.cue); break;
    case EngineEvent::Type::Finished:
    case EngineEvent::Type::Stopped:
    case EngineEvent::Type::Error: m_outcomes[event.cue] = Outcome{event.type, event.message}; break;
    default: return;
    }
    refreshCell(event.cue, State, {Qt::DisplayRole, Qt::ToolTipRole, Qt::ForegroundRole});
}

void CueTreeModel::clearOutcomes()
{
    beginResetModel();
    m_outcomes.clear();
    endResetModel();
}

QModelIndex CueTreeModel::index(int row, int column, const QModelIndex& parent) const
{
    const Node* p = nodeAt(parent);
    if (row < 0 || column < 0 || column >= ColumnCount || row >= static_cast<int>(p->children.size()))
        return {};
    return createIndex(row, column, p->children[static_cast<size_t>(row)]);
}

QModelIndex CueTreeModel::parent(const QModelIndex& child) const
{
    if (!child.isValid())
        return {};
    Node* p = nodeAt(child)->parent;
    return p == &m_root || !p ? QModelIndex() : createIndex(p->row, 0, p);
}

int CueTreeModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid() && parent.column() != 0)
        return 0;
    return static_cast<int>(nodeAt(parent)->children.size());
}

int CueTreeModel::columnCount(const QModelIndex&) const { return ColumnCount; }

QVariant CueTreeModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    switch (section) {
    case Number: return QStringLiteral("Numéro");
    case Name: return QStringLiteral("Nom");
    case Start: return QStringLiteral("Départ");
    case Type: return QStringLiteral("Type");
    case PreWait: return QStringLiteral("Pré-attente");
    case Action: return QStringLiteral("Action");
    case Length: return QStringLiteral("Durée");
    case Loops: return QStringLiteral("Boucles");
    case PostWait: return QStringLiteral("Post-attente");
    case State: return QStringLiteral("État");
    case Meter: return QStringLiteral("Niveau");
    }
    return {};
}

QString CueTreeModel::actionText(const Cue& cue) const
{
    if (const auto* w = cue.paramsAs<WaitParams>())
        return formatDuration(w->duration);
    if (const auto* g = cue.paramsAs<GroupParams>())
        return groupModeText(g->mode);
    if (cue.paramsAs<AudioParams>())
        return mediaPath(cue).isEmpty() ? QStringLiteral("(aucun fichier)") : QFileInfo(mediaPath(cue)).fileName();
    const ICueType* type = m_project->types().find(cue.type());
    if (type && type->usesTargets()) {
        QStringList names;
        for (const CueId& t : cue.targets) {
            const Cue* target = m_project->findCue(t);
            names << (target ? (target->number.isEmpty() ? cueLabel(*target) : target->number.text())
                             : QStringLiteral("(introuvable)"));
        }
        return names.join(QStringLiteral(", "));
    }
    return {};
}

QString CueTreeModel::mediaProblem(const Cue& cue) const
{
    // Fichier d'une cue Audio vu par la bibliothèque multimédia (le modèle ne touche pas au disque).
    if (!cue.paramsAs<AudioParams>() || mediaPath(cue).isEmpty())
        return {};
    const auto info = mediaInfo(mediaPath(cue));
    if (!info)
        return {};
    if (info->status == MediaFileInfo::Status::Missing)
        return QStringLiteral("Fichier introuvable");
    if (info->status == MediaFileInfo::Status::Unreadable)
        return QStringLiteral("Fichier illisible");
    if (info->kind != MediaFileInfo::Kind::Audio && info->kind != MediaFileInfo::Kind::Unknown)
        return QStringLiteral("Pas un fichier audio");
    return {};
}

QString CueTreeModel::stateText(const Cue& cue) const
{
    const auto it = m_status.active.find(cue.id());
    if (it != m_status.active.end())
        switch (it->second) {
        case CueRunState::PreWait: return QStringLiteral("Pré-attente");
        case CueRunState::PostWait: return QStringLiteral("Post-attente");
        case CueRunState::Paused: return QStringLiteral("En pause");
        default: return QStringLiteral("En cours");
        }
    if (const auto outcome = m_outcomes.find(cue.id()); outcome != m_outcomes.end()) {
        switch (outcome->second.type) {
        case EngineEvent::Type::Finished: return QStringLiteral("Terminée");
        case EngineEvent::Type::Stopped: return QStringLiteral("Arrêtée");
        default: return QStringLiteral("Échec");
        }
    }
    if (const QString problem = mediaProblem(cue); !problem.isEmpty())
        return problem;
    if (const OutputProblem* output = outputProblem(cue))
        return output->label;
    if (!cue.enabled)
        return QStringLiteral("Désactivée");
    if (const auto issues = m_issues.find(cue.id()); issues != m_issues.end())
        return hasErrors(issues->second) ? QStringLiteral("Invalide") : QStringLiteral("Attention");
    return {};
}

QVariant CueTreeModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid())
        return {};
    const Node* node = nodeAt(index);
    if (!node->cue) { // ligne de liste
        if ((role == Qt::DisplayRole) && index.column() == Name)
            return node->list->name;
        return {};
    }
    const Cue& cue = *node->cue;
    const auto* group = cue.paramsAs<GroupParams>();

    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        switch (index.column()) {
        case Number: return cue.number.text();
        case Name: return cue.name;
        case Type: {
            const ICueType* type = m_project->types().find(cue.type());
            return type ? type->displayName() : QStringLiteral("Inconnu (%1)").arg(cue.type());
        }
        case Start: {
            // 0.3.1 : comment la cue démarre sans GO (vide : au GO), même règle que le moteur.
            if (role == Qt::EditRole)
                return {};
            const auto start = autoStartOf(*m_project, cue.id());
            if (!start)
                return {};
            const Cue* from = m_project->findCue(start->from);
            const QString ref = from->number.isEmpty() ? from->name : from->number.text();
            return start->mode == ContinueMode::AutoContinue ? QStringLiteral("⇉ pendant %1").arg(ref)
                                                             : QStringLiteral("↳ après %1").arg(ref);
        }
        case PreWait: return formatDuration(cue.preWait);
        case Action: return actionText(cue);
        case Loops:
            if (!group)
                return {};
            return group->loop.isInfinite() ? QStringLiteral("∞") : QString::number(group->loop.count);
        case PostWait: return formatDuration(cue.postWait);
        case State: return stateText(cue);
        case Length:
            if (role == Qt::EditRole)
                return {};
            if (const auto* a = cue.paramsAs<AudioParams>())
                return audioDurationText(mediaPath(cue), *a, mediaInfo(mediaPath(cue)), m_probing);
            if (const auto* w = cue.paramsAs<WaitParams>())
                return formatClock(w->duration);
            return {};
        }
    }
    if (role == TargetRole)
        return !m_target.isNull() && cue.id() == m_target;
    if ((role == MeterLevelRole || role == MeterHoldRole || role == MeterClipRole) && index.column() == Meter) {
        const auto m = m_meters.find(cue.id());
        if (m == m_meters.end())
            return {};
        return role == MeterLevelRole ? QVariant(m->second.levelDb)
                                      : role == MeterHoldRole ? QVariant(m->second.holdDb) : QVariant(m->second.clipped);
    }
    if (role == Qt::ToolTipRole && index.column() == Start) {
        const auto start = autoStartOf(*m_project, cue.id());
        if (!start)
            return QStringLiteral("Démarre au GO.");
        const QString from = cueLabel(*m_project->findCue(start->from));
        if (start->mode == ContinueMode::AutoContinue)
            return QStringLiteral("Démarre pendant la cue « %1 », après sa post-attente comptée depuis son départ.").arg(from);
        return start->bySequentialGroup
                   ? QStringLiteral("Démarre à la fin de la cue « %1 » (groupe séquentiel), plus sa post-attente.").arg(from)
                   : QStringLiteral("Démarre à la fin de la cue « %1 », plus sa post-attente.").arg(from);
    }
    if (role == Qt::ToolTipRole && index.column() == Meter) {
        const auto m = m_meters.find(cue.id());
        if (m == m_meters.end())
            return {};
        return QStringLiteral("Crête maintenue %1 dBFS%2")
            .arg(m->second.holdDb, 0, 'f', 1)
            .arg(m->second.clipped ? QStringLiteral(" · écrêtage (Exécution › Réinitialiser les crêtes)") : QString());
    }
    if (role == Qt::FontRole && !m_target.isNull() && cue.id() == m_target) {
        QFont bold;
        bold.setBold(true);
        return bold;
    }
    if ((role == TimesRole || role == ProgressRole) && index.column() == State) {
        const auto* a = cue.paramsAs<AudioParams>();
        const auto snap = m_playback.find(cue.id());
        if (!a || snap == m_playback.end())
            return {};
        const PlaybackTimes t = playbackTimes(*a, passLength(*a, mediaInfo(mediaPath(cue))), snap->second);
        if (role == TimesRole)
            return t.text();
        return t.fraction < 0 ? QVariant() : QVariant(t.fraction);
    }
    if (role == Qt::DecorationRole) {
        if (index.column() == Type)
            return cueTypeIcon(cue.type());
        if (index.column() == Number && cue.id() == m_status.playhead)
            return playheadIcon();
        if (index.column() == Name && cue.color != CueColor::None)
            return colorChip(cue.color);
        return {};
    }
    if (role == Qt::ToolTipRole && index.column() == Length) {
        const auto* a = cue.paramsAs<AudioParams>();
        const auto info = a ? mediaInfo(mediaPath(cue)) : std::nullopt;
        if (!info)
            return {};
        if (info->status != MediaFileInfo::Status::Ready)
            return info->error;
        QString beyond;
        if (a->out && info->duration && *a->out > Duration(info->duration->count()))
            beyond = QStringLiteral("\nFin (%1) au-delà du fichier : la lecture s'arrête à sa fin réelle.").arg(formatClock(*a->out));
        return QStringLiteral("Fichier : %1, %2 Hz, %3 canal(aux), %4 (%5)%6")
            .arg(info->duration ? formatClock(Duration(info->duration->count())) : QStringLiteral("durée inconnue"))
            .arg(info->sampleRate)
            .arg(info->channels)
            .arg(info->codec,
                 info->durationFromHeader ? QStringLiteral("durée lue dans l'en-tête") : QStringLiteral("durée décomptée"))
            .arg(beyond);
    }
    if (role == Qt::ToolTipRole && index.column() == State) {
        if (const auto times = data(index, TimesRole); times.isValid())
            return QStringLiteral("Écoulé / restant : %1").arg(times.toString());
    }
    if (role == Qt::ToolTipRole) {
        QStringList lines;
        if (const auto outcome = m_outcomes.find(cue.id());
            outcome != m_outcomes.end() && outcome->second.type == EngineEvent::Type::Error)
            lines << QStringLiteral("Échec : %1").arg(outcome->second.message);
        if (!mediaProblem(cue).isEmpty()) {
            const auto info = mediaInfo(mediaPath(cue));
            lines << (info->status == MediaFileInfo::Status::Missing
                          ? QStringLiteral("Fichier introuvable : « %1 ». Cue › Rechercher les fichiers manquants…, ou "
                                           "« Relier… » dans l'inspecteur.")
                                .arg(info->path)
                          : info->error.isEmpty() ? QStringLiteral("« %1 » n'est pas un fichier audio.").arg(info->path)
                                                  : info->error);
        }
        if (const OutputProblem* output = outputProblem(cue))
            lines << output->detail;
        const auto issues = m_issues.find(cue.id());
        if (issues == m_issues.end())
            return lines.isEmpty() ? QVariant() : QVariant(lines.join(QLatin1Char('\n')));
        for (const ValidationIssue& issue : issues->second)
            lines << issue.message;
        return lines.join(QLatin1Char('\n'));
    }
    if (role == Qt::ForegroundRole) {
        if (index.column() == State) {
            if (const auto o = m_outcomes.find(cue.id()); o != m_outcomes.end() && !m_status.active.count(cue.id()))
                return QBrush(QColor(o->second.type == EngineEvent::Type::Error ? theme::kFailure : theme::kMuted));
        }
        if (index.column() == State && (!mediaProblem(cue).isEmpty() || outputProblem(cue)) && !m_status.active.count(cue.id()))
            return QBrush(QColor(theme::kFailure));
        if (!cue.enabled)
            return QBrush(QColor(theme::kMuted));
        if (const auto issues = m_issues.find(cue.id()); issues != m_issues.end() && hasErrors(issues->second))
            return QBrush(QColor(theme::kFailure));
    }
    if (role == Qt::BackgroundRole) {
        const auto it = m_status.active.find(cue.id());
        if (it != m_status.active.end()) {
            QColor c(it->second == CueRunState::Running ? theme::kRunning : theme::kWaiting);
            c.setAlpha(80);
            return QBrush(c);
        }
        if (cue.color != CueColor::None) { // teinte légère de la couleur de la cue
            QColor c = cueColorValue(cue.color);
            c.setAlpha(38);
            return QBrush(c);
        }
    }
    return {};
}

Qt::ItemFlags CueTreeModel::flags(const QModelIndex& index) const
{
    const bool editing = m_dispatcher.mode() == AppMode::Edit;
    // Racine (zone vide sous les cues) : Qt refuse le survol d'un glisser si elle n'accepte pas
    // de dépôt, et le dépôt n'arrive jamais (Linux réel, 2026-12-13). Le modèle décide ensuite
    // (canDropMimeData : fichiers seulement, à la fin de la liste au-dessus).
    if (!index.isValid())
        return editing ? Qt::ItemIsDropEnabled : Qt::NoItemFlags;
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    const Node* node = nodeAt(index);
    // Glisser-déposer, Mode Édition seulement : les cues se glissent ; seuls les listes et les
    // groupes acceptent un dépôt « sur » leur ligne.
    if (editing && (!node->cue || m_project->canContainChildren(ContainerRef::group(node->cue->id()))))
        f |= Qt::ItemIsDropEnabled;
    if (!node->cue)
        return f;
    if (editing)
        f |= Qt::ItemIsDragEnabled;
    const Cue& cue = *node->cue;
    const ICueType* type = m_project->types().find(cue.type());
    bool editable = false;
    switch (index.column()) {
    case Number:
    case Name:
    case PreWait:
    case PostWait: editable = type != nullptr; break;
    case Action: editable = cue.paramsAs<WaitParams>() || cue.paramsAs<GroupParams>() || (type && type->usesTargets()); break;
    case Loops: editable = cue.paramsAs<GroupParams>() != nullptr; break;
    default: break;
    }
    return editable ? f | Qt::ItemIsEditable : f;
}

// ---- Glisser-déposer ----

namespace {
constexpr char kDragMimeType[] = "application/x-cueba-libre-drag";
}

QStringList CueTreeModel::mimeTypes() const
{
    return {QString::fromLatin1(kFragmentMimeType), QString::fromLatin1(kDragMimeType), QStringLiteral("text/uri-list")};
}

QMimeData* CueTreeModel::createCueMimeData(const std::vector<CueId>& cues) const
{
    const CueFragment fragment = extractFragment(*m_project, cues);
    if (fragment.roots.empty())
        return nullptr;
    auto* mime = new QMimeData;
    mime->setData(QString::fromLatin1(kFragmentMimeType), serializeCueFragment(fragment, m_project->types(), m_projectDir));
    QStringList labels;
    for (const CueId& id : fragment.roots)
        labels << cueLabel(*m_project->findCue(id));
    mime->setText(labels.join(QLatin1Char('\n')));
    return mime;
}

QMimeData* CueTreeModel::mimeData(const QModelIndexList& indexes) const
{
    std::vector<CueId> cues;
    for (const QModelIndex& i : indexes)
        if (const CueId id = cueAt(i); !id.isNull() && std::find(cues.begin(), cues.end(), id) == cues.end())
            cues.push_back(id);
    QMimeData* mime = createCueMimeData(cues);
    if (!mime)
        return nullptr;
    QJsonArray roots;
    for (const CueId& id : displayOrderRoots(*m_project, cues))
        roots.append(id.toString());
    mime->setData(QString::fromLatin1(kDragMimeType),
                  QJsonDocument(QJsonObject{{QStringLiteral("window"), QString::fromLatin1(m_dragToken)},
                                            {QStringLiteral("cues"), roots}})
                      .toJson(QJsonDocument::Compact));
    return mime;
}

bool CueTreeModel::isOwnDrag(const QMimeData* data) const
{
    if (!data || !data->hasFormat(QString::fromLatin1(kDragMimeType)))
        return false;
    const QJsonObject o = QJsonDocument::fromJson(data->data(QString::fromLatin1(kDragMimeType))).object();
    return o.value(u"window").toString().toLatin1() == m_dragToken;
}

std::vector<CueId> CueTreeModel::draggedCues(const QMimeData* data) const
{
    std::vector<CueId> out;
    if (!isOwnDrag(data))
        return out;
    const QJsonObject o = QJsonDocument::fromJson(data->data(QString::fromLatin1(kDragMimeType))).object();
    for (const QJsonValue& v : o.value(u"cues").toArray())
        if (const CueId id = CueId::fromString(v.toString()); !id.isNull())
            out.push_back(id);
    return out;
}

std::optional<ContainerRef> CueTreeModel::dropTarget(const QMimeData* data, const QModelIndex& parent, int row, CueId* before) const
{
    if (!parent.isValid()) {
        // Fichiers dans la zone vide sous les cues, ou entre deux listes (essai Windows,
        // 2026-12-13 : « déposer n'importe où ») : à la fin de la liste juste au-dessus. Des
        // cues glissées n'y vont pas (aucun conteneur visé, comme avant).
        const bool files = data && data->hasUrls() && !data->hasFormat(QString::fromLatin1(kFragmentMimeType));
        if (!files || m_root.children.empty())
            return std::nullopt;
        const size_t above = row < 0 || static_cast<size_t>(row) > m_root.children.size()
                                 ? m_root.children.size() - 1
                                 : static_cast<size_t>(std::max(row - 1, 0));
        *before = CueId();
        return ContainerRef::list(m_root.children[above]->list->id);
    }
    const Node* node = nodeAt(parent);
    const ContainerRef container = node->cue ? ContainerRef::group(node->cue->id()) : ContainerRef::list(node->list->id);
    if (!m_project->canContainChildren(container)) {
        // Fichiers lâchés sur une cue qui n'est pas un groupe : juste après elle, dans son
        // conteneur (essai Mac réel, 2026-12-13 : seule la bande entre deux lignes acceptait le
        // dépôt). Des cues glissées n'y vont pas (curseur interdit, comme avant).
        const bool files = data && data->hasUrls() && !data->hasFormat(QString::fromLatin1(kFragmentMimeType));
        const Node* up = node->parent;
        if (!files || !node->cue || !up)
            return std::nullopt;
        const size_t next = static_cast<size_t>(node->row) + 1;
        *before = next < up->children.size() ? up->children[next]->cue->id() : CueId();
        return up->cue ? ContainerRef::group(up->cue->id()) : ContainerRef::list(up->list->id);
    }
    *before = row >= 0 && static_cast<size_t>(row) < node->children.size() ? node->children[static_cast<size_t>(row)]->cue->id()
                                                                           : CueId();
    return container;
}

bool CueTreeModel::canDropMimeData(const QMimeData* data, Qt::DropAction action, int row, int /*column*/,
                                   const QModelIndex& parent) const
{
    if (!data || m_dispatcher.mode() != AppMode::Edit)
        return false;
    if (!data->hasFormat(QString::fromLatin1(kFragmentMimeType)) && !data->hasUrls())
        return false;
    CueId before;
    const auto target = dropTarget(data, parent, row, &before);
    if (!target)
        return false;
    // Un groupe ne se déplace ni dans lui-même ni dans l'un de ses descendants (curseur interdit).
    if (action == Qt::MoveAction && !target->isList())
        for (const CueId& id : draggedCues(data))
            if (m_project->isAncestorOrSelf(id, target->groupId()))
                return false;
    return true;
}

bool CueTreeModel::dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column,
                                const QModelIndex& parent)
{
    if (action == Qt::IgnoreAction)
        return true;
    CueId before;
    const auto target = dropTarget(data, parent, row, &before);
    if (!data || !target)
        return false;
    (void)column;
    bool accepted = false;
    emit dropRequested(data, action, *target, before, &accepted);
    return accepted;
}

Result<std::unique_ptr<ICommand>> CueTreeModel::editCommand(const Cue& cue, int column, const QVariant& value) const
{
    const Project& p = m_dispatcher.project();
    const QString text = value.toString();
    switch (column) {
    case Number: return edit::number(p, cue.id(), text);
    case Name: return edit::name(p, cue.id(), text);
    case PreWait:
    case PostWait: {
        auto d = parseDuration(text);
        if (!d.ok())
            return d.error();
        return column == PreWait ? edit::preWait(p, cue.id(), d.value()) : edit::postWait(p, cue.id(), d.value());
    }
    case Loops: {
        const QString t = text.trimmed();
        bool ok = false;
        const int n = t == QStringLiteral("∞") ? 0 : t.toInt(&ok);
        if (t != QStringLiteral("∞") && (!ok || n < 0))
            return Error{ErrorCode::InvalidArgument,
                         QStringLiteral("Boucles « %1 » invalide : un nombre entier, ou 0 (ou ∞) pour l'infini.").arg(t)};
        return edit::groupLoop(p, cue.id(), LoopConfig{n});
    }
    case Action: {
        if (cue.paramsAs<WaitParams>()) {
            auto d = parseDuration(text);
            if (!d.ok())
                return d.error();
            return edit::waitDuration(p, cue.id(), d.value());
        }
        if (cue.paramsAs<GroupParams>()) {
            const QString t = text.trimmed();
            if (t.compare(groupModeText(GroupMode::Sequential), Qt::CaseInsensitive) == 0)
                return edit::groupMode(p, cue.id(), GroupMode::Sequential);
            if (t.compare(groupModeText(GroupMode::Parallel), Qt::CaseInsensitive) == 0)
                return edit::groupMode(p, cue.id(), GroupMode::Parallel);
            return Error{ErrorCode::InvalidArgument, QStringLiteral("Mode de groupe « %1 » inconnu.").arg(t)};
        }
        // Cibles : numéros de cues séparés par des virgules, points-virgules ou espaces.
        std::vector<CueId> targets;
        static const QRegularExpression sep(QStringLiteral("[,;\\s]+"));
        for (const QString& part : text.split(sep, Qt::SkipEmptyParts)) {
            auto number = CueNumber::parse(part);
            if (!number.ok())
                return number.error();
            const Cue* target = p.findByNumber(number.value());
            if (!target)
                return Error{ErrorCode::NotFound, QStringLiteral("Aucune cue ne porte le numéro « %1 ».").arg(part)};
            targets.push_back(target->id());
        }
        return edit::targets(p, cue.id(), std::move(targets));
    }
    default: break;
    }
    return Error{ErrorCode::InvalidArgument, QStringLiteral("Cette colonne n'est pas modifiable.")};
}

bool CueTreeModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (role != Qt::EditRole || !(flags(index) & Qt::ItemIsEditable))
        return false;
    const Cue* cue = m_dispatcher.project().findCue(cueAt(index));
    if (!cue)
        return false;
    if (data(index, Qt::EditRole).toString() == value.toString())
        return true; // aucune modification : pas d'étape d'annulation vide
    auto command = editCommand(*cue, index.column(), value);
    if (!command.ok()) {
        emit editFailed(command.error().message);
        return false;
    }
    if (auto r = m_dispatcher.execute(std::move(command).value()); !r.ok()) {
        emit editFailed(r.error().message);
        return false;
    }
    return true;
}

QWidget* CueItemDelegate::createEditor(QWidget* parent, const QStyleOptionViewItem& option,
                                       const QModelIndex& index) const
{
    // L'index peut venir du filtre (proxy) : on remonte au modèle des cues.
    QModelIndex source = index;
    while (const auto* proxy = qobject_cast<const QAbstractProxyModel*>(source.model()))
        source = proxy->mapToSource(source);
    const auto* model = qobject_cast<const CueTreeModel*>(source.model());
    if (model && source.column() == CueTreeModel::Action) {
        const Cue* cue = model->project().findCue(model->cueAt(source));
        if (cue && cue->paramsAs<GroupParams>()) {
            auto* combo = new QComboBox(parent);
            combo->addItems({groupModeText(GroupMode::Sequential), groupModeText(GroupMode::Parallel)});
            return combo;
        }
    }
    return QStyledItemDelegate::createEditor(parent, option, index);
}

void CueItemDelegate::setEditorData(QWidget* editor, const QModelIndex& index) const
{
    // Une saisie en cours n'est jamais écrasée par un rafraîchissement (changement d'état d'une
    // cue, modification venue d'ailleurs) : l'opérateur garde ce qu'il a tapé.
    if (auto* line = qobject_cast<QLineEdit*>(editor); line && line->isModified())
        return;
    if (auto* combo = qobject_cast<QComboBox*>(editor)) {
        combo->setCurrentText(index.data(Qt::EditRole).toString());
        return;
    }
    QStyledItemDelegate::setEditorData(editor, index);
}

void CueItemDelegate::setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const
{
    if (auto* combo = qobject_cast<QComboBox*>(editor)) {
        model->setData(index, combo->currentText(), Qt::EditRole);
        return;
    }
    QStyledItemDelegate::setModelData(editor, model, index);
}

void CueItemDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    const QVariant times = index.column() == CueTreeModel::State ? index.data(CueTreeModel::TimesRole) : QVariant();
    if (!times.isValid()) {
        QStyledItemDelegate::paint(painter, option, index);
    } else {
        // « En cours  01:23.4 / −00:45.1 » et une barre de progression en bas de la cellule.
        QStyleOptionViewItem opt(option);
        initStyleOption(&opt, index);
        opt.text = opt.text + QStringLiteral("  ") + times.toString();
        const QWidget* widget = option.widget;
        QStyle* style = widget ? widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);
        if (const QVariant f = index.data(CueTreeModel::ProgressRole); f.isValid()) {
            const QRect bar(option.rect.left() + 2, option.rect.bottom() - 3, option.rect.width() - 4, 3);
            const bool paused = opt.text.startsWith(QStringLiteral("En pause"));
            painter->fillRect(bar, QColor(0x3a, 0x3d, 0x45));
            QRect done = bar;
            done.setWidth(int(bar.width() * std::clamp(f.toDouble(), 0.0, 1.0)));
            painter->fillRect(done, QColor(paused ? theme::kWaiting : theme::kRunning));
        }
    }
    // Colonne Niveau : vumètre de la cue (en cours, ou témoin d'écrêtage encore allumé).
    if (index.column() == CueTreeModel::Meter) {
        if (const QVariant level = index.data(CueTreeModel::MeterLevelRole); level.isValid()) {
            const MeterReading r{level.toDouble(), index.data(CueTreeModel::MeterHoldRole).toDouble(),
                                 index.data(CueTreeModel::MeterClipRole).toBool()};
            LevelMeter::paintMeter(*painter, option.rect.adjusted(4, 4, -4, -4), Qt::Horizontal, r);
        }
    }
    // Cible du transport : repère vertical à gauche de la ligne (colonne Numéro).
    if (index.column() == CueTreeModel::Number && index.data(CueTreeModel::TargetRole).toBool())
        painter->fillRect(QRect(option.rect.left(), option.rect.top(), 4, option.rect.height()), QColor(theme::kAccent));
}

} // namespace cueba::ui
