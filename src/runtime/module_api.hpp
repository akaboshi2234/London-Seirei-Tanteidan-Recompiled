#pragma once

// Version of the engine-module <-> launcher ABI (libprogram*.so / program*.dll).
//
// 1 (implicit): modules built before module_api_version() existed (v0.3/v0.4).
// 2: exports module_api_version() and the progress/gameplay/debug capabilities
//    introduced since v0.3. New capabilities are always optional in the host,
//    so modules with an older API keep running; an incompatible layout or a
//    newer API is detected before starting and can be rebuilt automatically.
#define LONDON_MODULE_API_VERSION 2u
// Size of the serialized PS1 machine (Cpu / Machine) shared with every module.
#define LONDON_MODULE_LAYOUT_SIZE 3676196u
