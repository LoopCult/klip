# Klip

A free clipper (wave shaper) plugin by [Loop Cult](https://loopcult.com): cut everything above a ceiling, and watch it happen.

* **Input / Output** with a Link switch (the output follows the input in the opposite direction), **Ceiling** and **Mix**.
* **Six curves** - Hard, Tanh, Atan, Cubic, Sine, Fold. All of them leave quiet signals untouched and flatten at the ceiling.
* **Oversampling** Off / 2x / 4x / 8x (linear phase, latency reported to the host, dry path aligned).
* **Scope** - what comes in (red) against what passes (yellow), with the ceiling marked. Windows from 10 ms to 100 ms, or 1/4 to 4 bars synced to the host. Freeze included.
* **Meters** before and after the clipper.

Formats: VST3, Audio Unit (macOS), Standalone. macOS 11+ (Apple Silicon and Intel), Windows 10/11 (x64).

## Download

Installers (macOS `.pkg`, Windows `.exe`) are on the
[Releases](https://github.com/LoopCult/klip/releases) page.

* macOS: signed and notarized by Apple.
* Windows: not code-signed. SmartScreen may show "Windows protected your PC";
  choose **More info -> Run anyway**.

## Build from source

Requires CMake 3.22+ and a C++17 compiler (Xcode on macOS, Visual Studio on Windows).
JUCE 8.0.4 is downloaded automatically.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Offline test:

```bash
cmake --build build --target KlipTest --config Release
./build/KlipTest_artefacts/Release/KlipTest
```

## License

AGPL-3.0, see [LICENSE](LICENSE) and [NOTICE](NOTICE). The idea follows PeakEater by vvvar; no code from it is used. The Loop Cult name and logo are not part of the license.
