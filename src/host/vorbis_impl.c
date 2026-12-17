/* stb_vorbis, the Ogg Vorbis decoder (src/third_party/stb), as its own file: it leaves short macros behind. Used by titlemusic.c only. */
#ifndef __ANDROID__
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#endif
#include "../third_party/stb/stb_vorbis.c"
#endif
