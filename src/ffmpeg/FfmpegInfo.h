#pragma once

#include "core/Result.h"

#include <QString>

#include <vector>

namespace cueba::ffmpeg {

// Une bibliothèque FFmpeg réellement chargée par le processus.
struct LibraryInfo {
    QString name;           // « libavcodec »…
    unsigned headerVersion; // version des en-têtes utilisés à la compilation (AV_VERSION_INT)
    unsigned runtimeVersion; // version de la bibliothèque chargée
    QString license;        // chaîne renvoyée par <lib>_license()
};

struct Info {
    QString version;       // av_version_info()
    QString configuration; // avutil_configuration() : options de ./configure
    std::vector<LibraryInfo> libraries;
};

// Interroge les bibliothèques FFmpeg chargées.
Info info();

// Licence exigée pour Cueba - Libre : LGPL 2.1 ou ultérieure, rien de GPL ni de non libre.
inline constexpr const char* kRequiredLicense = "LGPL version 2.1 or later";

// Vérifie que chaque bibliothèque est en LGPL 2.1+, que ./configure n'a reçu ni --enable-gpl
// ni --enable-nonfree ni --enable-version3, et que la bibliothèque chargée est bien celle des
// en-têtes de compilation (pas une autre FFmpeg du système). Message en français sinon.
Result<Info> checkLicense(Info info);
inline Result<Info> checkLicense() { return checkLicense(info()); }

} // namespace cueba::ffmpeg
