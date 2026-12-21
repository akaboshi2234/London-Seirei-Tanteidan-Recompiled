// Minimal stand-in for a compiled London game module (libprogram*.so /
// program*.dll), used by the launcher compatibility tests. It exposes the
// baseline runtime ABI and can simulate older/newer or broken modules.
#include <cstdint>

#if defined(_WIN32)
#define FIXTURE_EXPORT extern "C" __declspec(dllexport)
#else
#define FIXTURE_EXPORT extern "C" __attribute__((visibility("default")))
#endif

#ifndef FIXTURE_LAYOUT
#define FIXTURE_LAYOUT 3676196u
#endif
#ifndef FIXTURE_API
#define FIXTURE_API 2u
#endif

FIXTURE_EXPORT unsigned machine_size() { return FIXTURE_LAYOUT; }
#ifndef FIXTURE_MISSING_EXECUTE
FIXTURE_EXPORT int execute(void*, unsigned, unsigned) { return 0; }
#endif
FIXTURE_EXPORT void rgb(void*, std::uint8_t*) {}
FIXTURE_EXPORT void audio_frame(void*, std::int16_t*) {}
FIXTURE_EXPORT void view_begin(void*, int) {}
FIXTURE_EXPORT int view_rgb(void*, std::uint8_t*, int) { return 0; }
FIXTURE_EXPORT void gameplay_options(unsigned, unsigned) {}
FIXTURE_EXPORT void debug_survival(unsigned) {}

#ifndef FIXTURE_LEGACY
// Current modules advertise their API and expose newer optional capabilities.
FIXTURE_EXPORT unsigned module_api_version() { return FIXTURE_API; }
FIXTURE_EXPORT unsigned take_game_events() { return 0; }
#endif
