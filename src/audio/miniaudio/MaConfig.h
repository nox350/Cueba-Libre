#pragma once

// Configuration de miniaudio, identique dans toutes les unités de compilation d'une même cible
// (elle change la disposition des structures).
//
// Application (Windows, macOS) : seuls les vrais backends du système, WASAPI et CoreAudio. Le
// backend « null », qui serait un faux périphérique, n'y existe pas (règle 2 du projet).
//
// Tests seulement (cible cueba_audio_miniaudio_test, CUEBA_MINIAUDIO_FOR_TESTS) : le backend
// « null » est ajouté, pour exercer le code du backend sur une machine sans carte son (GitHub
// Actions). Cette cible n'est jamais liée à l'application.
#define MA_ENABLE_ONLY_SPECIFIC_BACKENDS
#define MA_ENABLE_WASAPI
#define MA_ENABLE_COREAUDIO
#ifdef CUEBA_MINIAUDIO_FOR_TESTS
#define MA_ENABLE_NULL
#else
#define MA_NO_NULL
#endif
// Le décodage passe par FFmpeg : décodeurs, générateurs et moteur de miniaudio exclus.
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE

#include "miniaudio.h"
