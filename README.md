# Chalbi 3D

A landscape studio for Android. Shape islands, coasts, ridges and dunes, place solids over them, and let a path tracer running on the phone's GPU turn the scene into a finished picture.

The renderer is C++20 on Vulkan compute. The interface is Kotlin and Jetpack Compose.

## Features

- 20 ready-made scenes to open and change: deserts, toy-brick builds, hero halls and imaginary worlds
- Four landscapes grown from a seed, with height, roughness and erosion controls
- Sea with reflections and depth, or a drained salt flat
- Spheres, boxes, cones and rings that can be added, cut away or intersected, in matte, chrome, glass, rock or a glowing finish
- Building shapes: blocks, toy bricks, columns, arches, towers with windows that light up at night, caped heroes and a brick map of Florida
- A giant desert worm with sliders for its mouth, teeth, skin and direction, and robed walkers and weathered rocks to show its scale
- Orange dunes that run to the horizon, and wind-blown dust
- Sky with sun position, haze and clouds
- Quick preview while the camera moves, then a picture that sharpens pass by pass
- Draft, Balanced and Ultra quality, rendering of a selected area, guide lines and a small live preview
- Scenes saved on the phone, pictures saved to the gallery
- Rendering pauses in the background and eases off when the phone gets hot

## Requirements

Android 10 or newer with Vulkan 1.0.3 compute.

## Build

Needs JDK 17 or newer and the Android SDK with NDK 28.2.13676358 and CMake 3.31.6.

```
./gradlew assembleDebug
```

For a signed release, create `keystore.properties` in this folder with `storeFile`, `storePassword`, `keyAlias` and `keyPassword`, then run `./gradlew bundleRelease`. Git ignores the file. Without it the release build is unsigned.

## Tests

The engine also builds on a desktop, where it renders without a screen:

```
cmake -S native-tests -B build/native -G Ninja && cmake --build build/native
ctest --test-dir build/native --output-on-failure
build/native/render_scene island.ppm 0 64
```

`build/native/make_templates app/src/main/assets/templates` rewrites the ready-made scenes. Run it after changing how land is generated. `render_scene out.ppm scene.json 90 400 400` draws one, for its 240-pixel WebP picture.

This needs the Vulkan headers and any driver, including Mesa's software one, plus `glslc` on the PATH or in `$ANDROID_HOME/ndk`. If the validation layer is installed, the tests fail on any error it reports.

`./gradlew testDebugUnitTest` runs the Kotlin unit test. `./gradlew connectedDebugAndroidTest` runs the on-device tests.

## Layout

| Path | Contents |
| --- | --- |
| `app/src/main/java/com/chalbi3d` | Activity, `ui` (screen, controls, state), `engine` (native bridge) |
| `app/src/main/cpp/engine` | Vulkan setup, memory, scene, tile scheduler, ray tracer, render thread |
| `app/src/main/cpp/shaders` | Path tracer and tone mapping |
| `app/src/main/assets/templates` | Ready-made scenes with their pictures |
| `native-tests` | Desktop tests, scene renderer and the generator of the ready-made scenes |
| `docs/RELEASE_CHECKLIST.md` | Checks before each release |

## Third-party code

[JSON for Modern C++](https://github.com/nlohmann/json) 3.12.0, MIT License, in `app/src/main/cpp/third_party`. AndroidX, Jetpack Compose and Kotlin are used under the Apache License 2.0.
