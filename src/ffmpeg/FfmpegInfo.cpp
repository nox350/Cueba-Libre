#include "FfmpegInfo.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libswresample/swresample.h>
}

#include <QStringList>

namespace cueba::ffmpeg {

Info info()
{
    Info i;
    i.version = QString::fromUtf8(av_version_info());
    i.configuration = QString::fromUtf8(avutil_configuration());
    i.libraries = {
        {QStringLiteral("libavutil"), LIBAVUTIL_VERSION_INT, avutil_version(), QString::fromUtf8(avutil_license())},
        {QStringLiteral("libavcodec"), LIBAVCODEC_VERSION_INT, avcodec_version(), QString::fromUtf8(avcodec_license())},
        {QStringLiteral("libavformat"), LIBAVFORMAT_VERSION_INT, avformat_version(),
         QString::fromUtf8(avformat_license())},
        {QStringLiteral("libswresample"), LIBSWRESAMPLE_VERSION_INT, swresample_version(),
         QString::fromUtf8(swresample_license())},
    };
    return i;
}

Result<Info> checkLicense(Info i)
{
    QStringList problems;
    for (const LibraryInfo& lib : i.libraries) {
        if (lib.license != QLatin1String(kRequiredLicense))
            problems << QStringLiteral("%1 est sous « %2 » au lieu de « %3 »")
                            .arg(lib.name, lib.license, QLatin1String(kRequiredLicense));
        if (lib.headerVersion != lib.runtimeVersion)
            problems << QStringLiteral("%1 chargée (%2) différente de celle de la compilation (%3) : "
                                       "une autre FFmpeg est utilisée")
                            .arg(lib.name)
                            .arg(lib.runtimeVersion, 0, 16)
                            .arg(lib.headerVersion, 0, 16);
    }
    for (const char* flag : {"--enable-gpl", "--enable-nonfree", "--enable-version3"})
        if (i.configuration.contains(QLatin1String(flag)))
            problems << QStringLiteral("FFmpeg configurée avec %1").arg(QLatin1String(flag));
    if (!problems.isEmpty())
        return Error{ErrorCode::InvalidState,
                     QStringLiteral("FFmpeg n'est pas en LGPL 2.1+ : %1.").arg(problems.join(QStringLiteral(" ; ")))};
    return i;
}

} // namespace cueba::ffmpeg
