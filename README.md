# Klip

A clipper (wave shaper) by [Loop Cult](https://loopcult.com): cut everything above a ceiling, and watch it happen. A scope shows what comes in against what passes.

VST3 (macOS, Windows) and Audio Unit (macOS). Download the installers at [loopcult.com/klip](https://loopcult.com/klip/).

## Build

CMake 3.22+ and a C++17 compiler. JUCE 8.0.4 is downloaded automatically.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

## License

AGPL-3.0, see [LICENSE](LICENSE) and [NOTICE](NOTICE). The Loop Cult name and logo are not part of the license.
