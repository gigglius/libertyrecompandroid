# Quest 3 VR development references

These references support the **standalone Android/ARM64 Quest 3** VR prototype for LibertyRecompAndroid. They are reference projects and documentation, not code already integrated into this repository.

## Start here

1. **[Meta OpenXR SDK and samples](https://github.com/meta-quest/Meta-OpenXR-SDK)**  
   Official Quest-native OpenXR examples. Start with `XrInput` for action-based controller input and `XrControllers` for controller-related examples. Check each sample's target-device notes before adopting an extension.

2. **[Khronos OpenXR SDK Sources — hello_xr](https://github.com/KhronosGroup/OpenXR-SDK-Source/tree/main/src/tests/hello_xr)**  
   A baseline OpenXR application demonstrating instance/session setup, frame handling, swapchains, and tracked views/controllers. Meta's guide explains how to build and run it on Quest.

3. **[Quest-OpenXR-Vulkan](https://github.com/danwillm/Quest-OpenXR-Vulkan)**  
   A small native Android/C++ OpenXR + Vulkan example. Useful as an architecture reference when connecting OpenXR rendering to this project's Vulkan renderer. Verify its current build status and dependencies before copying code.

4. **[Khronos OpenXR SDK](https://github.com/KhronosGroup/OpenXR-SDK)**  
   OpenXR headers, loader, and supporting development resources.

## Official setup documentation

- [Meta: OpenXR support on Quest](https://developers.meta.com/vr/documentation/native/android/mobile-openxr/)
- [Meta: Build and run hello_xr on Quest](https://developers.meta.com/vr/documentation/native/android/mobile-build-run-hello-xr-app/)
- [Meta: OpenXR core concepts](https://developers.meta.com/vr/documentation/native/android/mobile-openxr-core-concepts/)

## Suggested integration order

1. Build and launch `hello_xr` on the Quest 3 as a standalone Android app.
2. Confirm headset view tracking and left/right controller action input.
3. Create a minimal OpenXR + Vulkan test scene and confirm both eye views render.
4. Integrate the OpenXR frame loop and per-eye rendering with LibertyRecompAndroid's existing SDL3/Vulkan platform layer.
5. Only after the test scene works, begin adapting the game camera and player controls for first-person VR.

## Important project notes

- This is a **development plan**, not a completed VR port. No OpenXR runtime integration or APK build is implied by adding these references.
- Keep the Android target on `arm64-v8a` and use the OpenXR Android loader version supported by current Meta documentation.
- Avoid mixing multiple competing XR lifecycle/frame loops. Decide which layer owns Android activity lifecycle, OpenXR session events, frame timing, and Vulkan swapchains before integrating.
- Use game assets only from a copy of the game you are legally entitled to use.

## Compatibility reminder

The sample repositories may use different SDK, NDK, Gradle, and OpenXR versions. Check their latest README/build files and licenses before importing code. Prefer the official Meta and Khronos documentation when sample instructions disagree.
