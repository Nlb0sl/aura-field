# Aura Field

Aura Field shows where a mix has room and which tracks share the same part of the sound field. Its terrain shows **Valleys** and **Peaks**, and its right panel lists the senders that overlap in the selected area.

Phase 1 analyzes the master signal without modifying it. Its top-down terrain maps four frequency bands against five stereo-balance regions. Contours mark equal energy levels. Lavender valleys and brass peaks are shown together; both accents represent sustained deviations from the selected profile.

## Connect two tracks

1. Insert **AURA FIELD** on the master.
2. Insert **AURA FIELD Sender** on each track or bus you want to inspect. Set the same link group on the master and senders.
3. Start DAW playback and select an area in the map, or select a frequency band to include all five stereo regions. The list shows senders sharing a region at the same playback time, sorted by their share of the overlapping energy from connected senders.

Sender passes the input through unchanged. It publishes band and stereo energy, DAW sample positions and available track metadata through local shared memory. The master can read senders in other processes that have access to the same temporary directory. If the host omits the track name, the master displays a fallback label. Use different link groups for independently playing projects.

For sessions saved with the role-switching build, replace track instances formerly set to Sender with the dedicated plug-in.

## Preview

Run a local browser preview from the repository root:

```sh
python3 -m http.server 8766 --bind 127.0.0.1 --directory Resources/ui
```

Open [the preview](http://127.0.0.1:8766/index.html). It uses a simulated mix. The plug-in uses the master input.

## Build

Use CMake 3.22 or newer and a C++17 compiler. CMake fetches the pinned JUCE version unless you supply `-DJUCE_DIR=/path/to/JUCE`.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

The master builds as VST3 and Standalone, plus AU on macOS, under `build/AuraField_artefacts/Release`. Sender builds as a separate VST3 and macOS AU under `build/AuraFieldSender_artefacts/Release`. See [the design and roadmap](docs/DESIGN.md) for future features.

To exercise the master and dedicated senders with synthetic audio, including senders in a separate process:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DAURA_BUILD_TESTS=ON
cmake --build build --config Release --target AuraFieldSenderTests
ctest --test-dir build -C Release --output-on-failure
```
