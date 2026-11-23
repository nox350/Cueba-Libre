#include "project/ProjectBundle.h"

#include "core/AtomicFile.h"
#include "project/ProjectFormat.h"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <set>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <sys/resource.h>
#include <sys/syscall.h>
#endif

namespace cueba {

namespace {

constexpr qint64 kChunk = 1 << 20; // 1 Mio

QString folderFor(std::optional<MediaKind> kind)
{
    if (!kind)
        return QStringLiteral("medias/Autres");
    switch (*kind) {
    case MediaKind::Audio: return QStringLiteral("medias/Sons");
    case MediaKind::Video: return QStringLiteral("medias/Vidéos");
    case MediaKind::Image: return QStringLiteral("medias/Images");
    }
    return QStringLiteral("medias/Autres");
}

// Genre que lit le type de la cue (fichier introuvable, ou genre non reconnu).
std::optional<MediaKind> kindFromCueType(const Project& project, const Cue& cue)
{
    if (const ICueType* type = project.types().find(cue.type()))
        for (MediaKind k : {MediaKind::Audio, MediaKind::Video, MediaKind::Image})
            if (type->acceptsMedia(k))
                return k;
    return std::nullopt;
}

// Nom accepté par le système de fichiers de destination ; « changed » si un caractère a été remplacé.
QString portableName(const QString& name, const FileSystemRules& rules, bool* changed)
{
    *changed = false;
    if (!rules.windowsNames)
        return name;
    QString out;
    out.reserve(name.size());
    for (const QChar c : name) {
        if (c.unicode() < 0x20 || QStringView(u"\"*/:<>?\\|").contains(c)) {
            out += QLatin1Char('_');
            *changed = true;
        } else {
            out += c;
        }
    }
    while (!out.isEmpty() && (out.endsWith(QLatin1Char('.')) || out.endsWith(QLatin1Char(' ')))) {
        out.chop(1);
        *changed = true;
    }
    // Noms réservés de Windows (« CON.wav », « nul »…), refusés par FAT, exFAT et NTFS sous Windows.
    const QString stem = out.section(QLatin1Char('.'), 0, 0).toUpper();
    static const QStringList reserved = [] {
        QStringList r{QStringLiteral("CON"), QStringLiteral("PRN"), QStringLiteral("AUX"), QStringLiteral("NUL")};
        for (int i = 1; i <= 9; ++i)
            r << QStringLiteral("COM%1").arg(i) << QStringLiteral("LPT%1").arg(i);
        return r;
    }();
    if (reserved.contains(stem)) {
        out.insert(stem.size(), QLatin1Char('_'));
        *changed = true;
    }
    if (out.isEmpty()) {
        out = QStringLiteral("fichier");
        *changed = true;
    }
    return out;
}

// Nom libre dans un dossier du paquet. Majuscules et minuscules sont toujours confondues : le
// paquet reste valable sur FAT, exFAT, NTFS et macOS, qui ne les distinguent pas.
QString uniqueName(const QString& name, std::set<QString>& taken)
{
    if (taken.insert(name.toCaseFolded()).second)
        return name;
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    const QString base = dot > 0 ? name.left(dot) : name;
    const QString ext = dot > 0 ? name.mid(dot) : QString();
    for (int n = 2;; ++n) {
        const QString candidate = QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(ext);
        if (taken.insert(candidate.toCaseFolded()).second)
            return candidate;
    }
}

void syncDirectory(const QString& path)
{
#ifdef Q_OS_UNIX
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_DIRECTORY);
    if (fd >= 0) {
        ::fsync(fd);
        ::close(fd);
    }
#else
    Q_UNUSED(path);
#endif
}

void lowerThisThreadPriority()
{
#ifdef __linux__
    // Processeur : nice 10 pour ce seul fil (sous Linux, setpriority vise le thread).
    (void)setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), 10);
    // Disque : classe « best effort », niveau le plus bas (7). Pas la classe « idle », qui
    // pourrait ne jamais avancer pendant une lecture continue.
    constexpr int kWhoProcess = 1, kClassBestEffort = 2, kClassShift = 13;
    (void)syscall(SYS_ioprio_set, kWhoProcess, static_cast<int>(gettid()), (kClassBestEffort << kClassShift) | 7);
#endif
}

class Copier {
public:
    Copier(BundleControl& control, qint64 total, const std::function<void(const BundleProgress&)>& progress)
        : m_control(control), m_progress(progress)
    {
        m_state.total = total;
        m_clock.start();
    }

    bool cancelled()
    {
        if (m_control.lowPriority.load() && !m_lowered) {
            lowerThisThreadPriority();
            m_lowered = true;
        }
        return m_control.cancel.load();
    }

    void advance(qint64 bytes, const QString& file, bool force = false)
    {
        m_state.done += bytes;
        m_state.file = file;
        if (m_progress && (force || m_clock.elapsed() >= m_control.progressIntervalMs)) {
            m_clock.restart();
            m_progress(m_state);
        }
    }

    // Faux : annulé. Erreur : message en français.
    Result<bool> copy(const BundleFile& f, const QString& to)
    {
        QByteArray buffer(kChunk, Qt::Uninitialized);
        QByteArray sourceHash;
        {
            QFile in(f.source);
            if (!in.open(QIODevice::ReadOnly))
                return Error{ErrorCode::IoError, QStringLiteral("Lecture de « %1 » impossible : %2.").arg(f.originalName, in.errorString())};
            QFile out(to);
            if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly))
                return Error{ErrorCode::IoError, QStringLiteral("Écriture de « %1 » impossible : %2.").arg(f.target, out.errorString())};
            QCryptographicHash hash(QCryptographicHash::Sha256);
            qint64 copied = 0;
            for (;;) {
                if (cancelled())
                    return false;
                const qint64 n = in.read(buffer.data(), buffer.size());
                if (n < 0)
                    return Error{ErrorCode::IoError, QStringLiteral("Lecture de « %1 » interrompue : %2.").arg(f.originalName, in.errorString())};
                if (n == 0)
                    break;
                hash.addData(QByteArrayView(buffer.constData(), n));
                if (out.write(buffer.constData(), n) != n)
                    return Error{ErrorCode::IoError, QStringLiteral("Écriture de « %1 » interrompue (disque plein ou retiré ?) : %2.")
                                                         .arg(f.target, out.errorString())};
                copied += n;
                advance(n, f.originalName);
            }
            if (copied != f.size)
                return Error{ErrorCode::IoError, QStringLiteral("« %1 » a changé pendant le regroupement : recommencez.").arg(f.originalName)};
            if (!out.flush())
                return Error{ErrorCode::IoError, QStringLiteral("Écriture de « %1 » incomplète : %2.").arg(f.target, out.errorString())};
#ifdef Q_OS_UNIX
            if (::fsync(out.handle()) != 0)
                return Error{ErrorCode::IoError, QStringLiteral("Impossible de forcer « %1 » sur le disque.").arg(f.target)};
            // Demande au système d'oublier les pages de la copie, pour que la relecture vienne du
            // disque. Ce n'est qu'une demande : voir KNOWN_ISSUES (K28).
            (void)::posix_fadvise(out.handle(), 0, 0, POSIX_FADV_DONTNEED);
#endif
            sourceHash = hash.result();
        }
        // Relecture de la copie et comparaison.
        QFile back(to);
        if (!back.open(QIODevice::ReadOnly))
            return Error{ErrorCode::IoError, QStringLiteral("Relecture de « %1 » impossible : %2.").arg(f.target, back.errorString())};
        QCryptographicHash hash(QCryptographicHash::Sha256);
        qint64 read = 0;
        for (;;) {
            if (cancelled())
                return false;
            const qint64 n = back.read(buffer.data(), buffer.size());
            if (n < 0)
                return Error{ErrorCode::IoError, QStringLiteral("Relecture de « %1 » interrompue : %2.").arg(f.target, back.errorString())};
            if (n == 0)
                break;
            hash.addData(QByteArrayView(buffer.constData(), n));
            read += n;
            advance(n, f.originalName);
        }
        if (read != f.size || hash.result() != sourceHash)
            return Error{ErrorCode::IoError,
                         QStringLiteral("La copie de « %1 » ne correspond pas à l'original : le disque de destination est "
                                        "peut-être défectueux. Rien n'a été gardé.")
                             .arg(f.originalName)};
        return true;
    }

private:
    BundleControl& m_control;
    const std::function<void(const BundleProgress&)>& m_progress;
    BundleProgress m_state;
    QElapsedTimer m_clock;
    bool m_lowered = false;
};

} // namespace

QString formatDataSize(qint64 bytes)
{
    const auto one = [](double v) { return QString::number(v, 'f', 1).replace(QLatin1Char('.'), QLatin1Char(',')); };
    if (bytes >= (qint64(1) << 30))
        return one(double(bytes) / double(qint64(1) << 30)) + QStringLiteral(" Go");
    if (bytes >= (qint64(1) << 20))
        return one(double(bytes) / double(1 << 20)) + QStringLiteral(" Mo");
    if (bytes >= 1024)
        return one(double(bytes) / 1024.0) + QStringLiteral(" ko");
    return QStringLiteral("%1 octets").arg(bytes);
}

FileSystemRules FileSystemRules::forType(const QString& type)
{
    FileSystemRules r;
    r.type = type;
    const QString t = type.toLower();
    if (t == u"vfat" || t == u"msdos" || t == u"fat" || t == u"fat32" || t == u"fat16") {
        r.label = QStringLiteral("FAT32");
        r.windowsNames = true;
        r.maxFileSize = (qint64(4) << 30) - 1;
    } else if (t == u"exfat") {
        r.label = QStringLiteral("exFAT");
        r.windowsNames = true;
    } else if (t == u"ntfs" || t == u"ntfs3") {
        r.label = QStringLiteral("NTFS");
        r.windowsNames = true;
    } else if (t == u"fuseblk") {
        // Disque monté par FUSE : le plus souvent NTFS ou exFAT, sans moyen sûr de le savoir ici.
        r.label = QStringLiteral("exFAT ou NTFS");
        r.windowsNames = true;
    }
    return r;
}

int BundlePlan::renamedCount() const
{
    int n = 0;
    for (const BundleFile& f : files)
        n += f.renameReason.isEmpty() ? 0 : 1;
    return n;
}

BundlePlan planBundle(const Project& project, const std::map<QString, MediaKind>& kinds, const BundleTarget& target)
{
    BundlePlan plan;
    plan.projectName = project.name();
    plan.destination = QDir::cleanPath(target.destination);
    plan.rules = target.rules;
    plan.bytesAvailable = target.bytesAvailable;

    const QFileInfo dest(plan.destination);
    bool changed = false;
    const QString base = portableName(dest.fileName().isEmpty() ? QStringLiteral("Projet") : dest.fileName(), plan.rules, &changed);
    plan.projectFile = base + QLatin1Char('.') + QString::fromUtf16(kProjectFileExtension);

    const QFileInfo parent(dest.absolutePath());
    if (!parent.isDir() || !parent.isWritable())
        plan.blocking << QStringLiteral("Le dossier « %1 » n'existe pas ou n'accepte pas l'écriture.").arg(parent.absoluteFilePath());
    if (dest.exists()) {
        if (!dest.isDir())
            plan.blocking << QStringLiteral("« %1 » existe déjà et n'est pas un dossier.").arg(dest.fileName());
        else if (!QDir(plan.destination).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System))
            plan.blocking << QStringLiteral("Le dossier « %1 » n'est pas vide : choisissez un dossier vide ou un nouveau nom.")
                                 .arg(dest.fileName());
    }
    if (changed)
        plan.blocking << QStringLiteral("Le nom « %1 » n'est pas accepté par le système de fichiers %2 : choisissez un autre nom.")
                             .arg(dest.fileName(), plan.rules.label);

    std::map<QString, std::set<QString>> taken; // par dossier du paquet
    std::map<QString, size_t> missingIndex;
    project.forEachCue([&](const Cue& cue, int) {
        if (!cue.media || cue.media->path.isEmpty())
            return;
        const QString source = QDir::cleanPath(cue.media->path);
        if (plan.targets.count(source)) { // déjà prévu : copié une seule fois
            if (const auto m = missingIndex.find(source); m != missingIndex.end())
                plan.missing[m->second].cues << cueLabel(cue);
            return;
        }
        const QFileInfo file(source);
        const bool exists = file.isFile();
        std::optional<MediaKind> kind;
        if (const auto k = kinds.find(source); exists && k != kinds.end())
            kind = k->second;
        else
            kind = kindFromCueType(project, cue);
        const QString folder = folderFor(kind);
        const QString original = file.fileName();
        bool adapted = false;
        const QString portable = portableName(original, plan.rules, &adapted);
        const QString name = uniqueName(portable, taken[folder]);
        const QString targetPath = folder + QLatin1Char('/') + name;
        plan.targets[source] = targetPath;
        if (!exists) {
            missingIndex[source] = plan.missing.size();
            plan.missing.push_back({original, targetPath, {cueLabel(cue)}});
            return;
        }
        QString reason;
        if (adapted)
            reason = QStringLiteral("caractères refusés par %1").arg(plan.rules.label);
        else if (name != portable)
            reason = QStringLiteral("même nom qu'un autre fichier du paquet (majuscules et minuscules confondues)");
        plan.files.push_back({source, targetPath, original, reason, file.size()});
        plan.totalBytes += file.size();
        if (plan.rules.maxFileSize && file.size() > *plan.rules.maxFileSize)
            plan.blocking << QStringLiteral("« %1 » fait %2 : trop gros pour un disque en %3 (4 Go au plus par fichier). "
                                            "Utilisez un disque en exFAT, NTFS ou ext4.")
                                 .arg(original, formatDataSize(file.size()), plan.rules.label);
    });

    constexpr qint64 kMargin = 4 << 20; // projet, rapport et entrées de dossiers
    if (target.bytesAvailable && plan.totalBytes + kMargin > *target.bytesAvailable)
        plan.blocking << QStringLiteral("Espace libre insuffisant sur le disque de destination : %1 nécessaires, %2 disponibles.")
                             .arg(formatDataSize(plan.totalBytes + kMargin), formatDataSize(*target.bytesAvailable));
    return plan;
}

QByteArray bundleProjectJson(const Project& project, const BundlePlan& plan)
{
    MediaRemap remap;
    for (const auto& [source, relative] : plan.targets)
        remap[source] = plan.destination + QLatin1Char('/') + relative;
    return serializeProject(project, plan.destination, &remap);
}

QString bundleReportText(const BundlePlan& plan, const QDateTime& when)
{
    QStringList t;
    t << QStringLiteral("Cueba - Libre — rapport de regroupement pour l'export");
    t << QStringLiteral("Projet : %1").arg(plan.projectName);
    t << QStringLiteral("Regroupé le %1").arg(when.toString(QStringLiteral("dd/MM/yyyy 'à' HH:mm")));
    if (!plan.rules.label.isEmpty())
        t << QStringLiteral("Disque de destination : %1").arg(plan.rules.label);
    t << QString();
    t << QStringLiteral("Fichiers copiés et vérifiés (empreinte SHA-256 de l'original et de la copie) : %1, %2 au total")
             .arg(plan.files.size())
             .arg(formatDataSize(plan.totalBytes));
    for (const BundleFile& f : plan.files)
        t << QStringLiteral("  %1").arg(f.target);
    t << QString();
    if (plan.renamedCount() == 0) {
        t << QStringLiteral("Aucun fichier renommé.");
    } else {
        t << QStringLiteral("Fichiers renommés (nom d'origine → nom dans le paquet) : %1").arg(plan.renamedCount());
        for (const BundleFile& f : plan.files)
            if (!f.renameReason.isEmpty())
                t << QStringLiteral("  « %1 » → %2 (%3)").arg(f.originalName, f.target, f.renameReason);
    }
    t << QString();
    if (plan.missing.empty()) {
        t << QStringLiteral("Aucun fichier introuvable.");
    } else {
        t << QStringLiteral("Fichiers introuvables au moment du regroupement : %1").arg(plan.missing.size());
        for (const BundleMissing& m : plan.missing)
            t << QStringLiteral("  « %1 » (cue %2) : attendu en %3").arg(m.originalName, m.cues.join(QStringLiteral(", ")), m.target);
        t << QStringLiteral("  Pour les relier : Cue › Rechercher les fichiers manquants…");
    }
    return t.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

Result<BundleOutcome> runBundle(const BundlePlan& plan, const QByteArray& projectJson, BundleControl& control,
                                const std::function<void(const BundleProgress&)>& progress)
{
    if (!plan.blocking.isEmpty())
        return Error{ErrorCode::InvalidState, plan.blocking.join(QLatin1Char(' '))};
    const QFileInfo dest(plan.destination);
    const QString parent = dest.absolutePath();
    // Dossier temporaire dans le même dossier parent : même disque, donc renommage atomique à la fin.
    bool changed = false;
    QTemporaryDir work(parent + QLatin1Char('/') + portableName(dest.fileName(), plan.rules, &changed)
                       + QStringLiteral(".regroupement-inacheve-XXXXXX"));
    if (!work.isValid())
        return Error{ErrorCode::IoError, QStringLiteral("Impossible de créer le dossier de travail dans « %1 » : %2.")
                                             .arg(parent, work.errorString())};
    const QString root = work.path();

    std::set<QString> folders;
    for (const BundleFile& f : plan.files)
        folders.insert(QFileInfo(f.target).path());
    for (const QString& folder : folders)
        if (!QDir(root).mkpath(folder))
            return Error{ErrorCode::IoError, QStringLiteral("Impossible de créer le dossier « %1 » du paquet.").arg(folder)};

    Copier copier(control, plan.totalBytes * 2, progress);
    for (const BundleFile& f : plan.files) {
        auto r = copier.copy(f, root + QLatin1Char('/') + f.target);
        if (!r)
            return r.error();
        if (!r.value())
            return BundleOutcome{true, {}, {}};
    }
    if (copier.cancelled())
        return BundleOutcome{true, {}, {}};
    copier.advance(0, {}, true);

    const QString report = bundleReportText(plan, QDateTime::currentDateTime());
    if (auto r = writeFileAtomically(root + QLatin1Char('/') + plan.projectFile, projectJson); !r)
        return r.error();
    if (auto r = writeFileAtomically(root + QLatin1Char('/') + QString::fromUtf16(kBundleReportName), report.toUtf8()); !r)
        return r.error();
    for (const QString& folder : folders) {
        syncDirectory(root + QLatin1Char('/') + folder);
        syncDirectory(QFileInfo(root + QLatin1Char('/') + folder).absolutePath()); // medias/
    }
    syncDirectory(root);

    // Mise en place : le dossier de destination, s'il existe, est vide (vérifié par le plan ;
    // rmdir refuse de toute façon un dossier qui ne l'est plus).
    const bool existed = dest.exists();
    if (existed && !QDir(parent).rmdir(dest.fileName()))
        return Error{ErrorCode::IoError, QStringLiteral("Le dossier « %1 » n'est plus vide : regroupement abandonné, rien n'a été gardé.")
                                             .arg(dest.fileName())};
    if (!QDir().rename(root, plan.destination)) {
        if (existed)
            QDir(parent).mkdir(dest.fileName());
        return Error{ErrorCode::IoError, QStringLiteral("Impossible de nommer le paquet « %1 » : rien n'a été gardé.").arg(dest.fileName())};
    }
    work.setAutoRemove(false);
    syncDirectory(parent);
    return BundleOutcome{false, plan.destination + QLatin1Char('/') + plan.projectFile, report};
}

} // namespace cueba
