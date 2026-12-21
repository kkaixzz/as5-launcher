#pragma once
// AS5 version. The single source of truth is AS5_VERSION in the Makefile, which
// passes it in as AS5_VERSION_STRING (in-app label and updater) and derives the
// PKG param.sfo APP_VER / VERSION from it as AS5_APP_VER (2.1.2 -> "02.12").
#ifndef AS5_VERSION_STRING
#error "AS5_VERSION_STRING is not defined: build AS5 with its Makefile"
#endif
#ifndef AS5_APP_VER
#error "AS5_APP_VER is not defined: build AS5 with its Makefile"
#endif
// Git commit the PKG was built from (Makefile AS5_COMMIT). Shown in Settings >
// About and in /data/AS5/detect.log, so a PKG on the console can be matched to
// the exact source and CI run it came from.
#ifndef AS5_BUILD_COMMIT
#define AS5_BUILD_COMMIT "unknown"
#endif
