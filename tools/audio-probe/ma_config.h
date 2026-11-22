#pragma once

// Configuration de miniaudio, identique dans toutes les unités de compilation (elle change la
// disposition des structures). Seuls les vrais backends Linux sont compilés : le backend
// « null », qui serait un faux périphérique, n'existe pas (MA_NO_NULL).
#define MA_ENABLE_ONLY_SPECIFIC_BACKENDS
#define MA_ENABLE_ALSA
#define MA_ENABLE_PULSEAUDIO
#define MA_ENABLE_JACK
#define MA_NO_NULL
// Le décodage passera par FFmpeg : les décodeurs, générateurs et moteur de miniaudio sont exclus.
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE

#include "miniaudio.h"
