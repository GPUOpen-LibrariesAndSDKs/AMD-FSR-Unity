# AMD FSR Upscaling Plugin for Unity

## Introduction

This plugin is used to integrate AMD FSR™ Upscaling into Unity®. It currently supports:
* AMD FSR Version
  * [AMD FSR 2](https://gpuopen.com/fidelityfx-superresolution-2/)
  * [AMD FSR 3](https://gpuopen.com/fidelityfx-super-resolution-3/)
  * [AMD FSR Upscaling "Redstone" (AMD FSR 4)](https://gpuopen.com/amd-fsr-upscaling/)
* Render Pipeline
  * Unity HDRP@17.6.0
  * Unity URP@17.6.0
* Graphics API
  * DirectX® 12
  * Vulkan®
  * DirectX® 11

AMD FSR Upscaling is a cutting-edge upscaler that delivers significant image quality improvements over previous FSR generations. Our ML-powered upscaler (formerly AMD FidelityFX™ Super Resolution 4) uses neural networks to reconstruct visuals from lower-resolution frames that match or exceed native rendering quality, delivering a substantial boost in game performance.

Trained on high-quality game data using AMD Instinct™ GPUs, AMD FSR Upscaling leverages ML-based inference on AMD RDNA™ 4, RDNA™ 3, and RDNA™ 2 discrete graphics cards and select AMD Ryzen™ processors with integrated Radeon™ graphics, including RDNA™ 3.5 models, for optimal quality and performance. Backward compatibility is maintained through analytical upscaling paths with AMD FSR 3 for other compatible GPUs.

## Components

* `src` - FSR Upscaling plugin source code
* `unity_src\com.amd.fsr` - FSR main C# package for Unity
* `unity_src\com.unity.render-pipelines.high-definition@17.6.0` - Modified Unity HDRP@17.6.0 package for Unity 6.6
* `unity_src\com.unity.render-pipelines.universal@17.6.0` - Modified Unity URP@17.6.0 package for Unity 6.6

## Prerequisites

Before building and integrating the AMD FSR Upscaling plugin, ensure you have the following software developer tools installed:
* [CMake 3.15 or later](https://cmake.org/download/)
* [Visual Studio® 2019, 2022 or 2026](https://visualstudio.microsoft.com/downloads/) (with the C++ development workload)
* [Vulkan SDK](https://vulkan.lunarg.com/)

## Quick Integration

Follow the steps below to quickly integrate AMD FSR Upscaling “Redstone”, FSR 3, and FSR 2 into Unity HDRP/URP. <br>
For supported AMD Radeon™ RX 9000, RX 7000, and RX 6000 Series discrete GPUs, as well as select AMD Ryzen™ processors with integrated Radeon graphics, it provides AMD FSR Upscaling 4.1.2 on DirectX 12 and Vulkan. Other supported GPUs use FSR 3.1.6 on DirectX 12 and Vulkan, while DirectX 11 uses FSR 2.2.1.

* Build the FSR Upscaling plugin. **NOTE!** Pass any backend parameters you need (e.g., `-DDX11=ON`, `-DDX12=ON`, `-DVK=ON`). At least one must be enabled.
	```
	.\Build.bat -DDX11=ON -DDX12=ON -DVK=ON
	```
* Copy the `unity_src\com.amd.fsr` folder to the `Packages` folder in the project directory.
* Add `FSR_ADAPTER` to Project Settings - Player - Scripting Define Symbols.

	<img alt="Scripting Define Symbols" src="docs/scripting-define-symbols.png" width="450px">

### HDRP

* Enable the built-in **AMD** package in the Package Manager (**Built-in** > **AMD**). The integration runs through HDRP's FSR 2 code, which Unity only compiles with it.
* Move the `Library\PackageCache\com.unity.render-pipelines.high-definition@<hash>` folder to the `Packages` folder in the project directory. Unity 6 names the folder with a hash rather than the version.
* Copy the contents of `unity_src\com.unity.render-pipelines.high-definition@17.6.0` into that folder, replacing the files already there. The package here has no `.meta` files, so the folder keeps its own.
* Enable Dynamic resolution in Project Settings - Quality - HDRP, and add **AMD FSR** to **Advanced Upscalers by Priority**. Its **AMD FSR Mode** and **AMD FSR Sharpness** set the quality mode and sharpening. HDRP doesn't use `FSR Pass Control`.

	<img alt="Dynamic resolution" src="docs/dynamic-resolution.png" width="450px">
* Enable FSR in camera settings (**Allow AMD FSR**). **Use AMD FSR Custom Quality** and **Use AMD FSR Custom Attributes** set the quality mode and sharpening for that camera instead.

	<img alt="Allow FSR" src="docs/allow-fsr.png" width="450px">
* Besides HDRP's quality modes, a quality of 4, set from a script, gives FSR's native anti-aliasing at full resolution.

### URP

* Make sure the appropriate graphics API is set up in the Project Settings.

	<img alt="Graphics API" src="docs/graphics-api.png" width="450px">
* Move the `Library\PackageCache\com.unity.render-pipelines.universal@<hash>` folder to the `Packages` folder in the project directory. Unity 6 names the folder with a hash rather than the version.
* Copy the contents of `unity_src\com.unity.render-pipelines.universal@17.6.0` into that folder, replacing the files already there. The package here has no `.meta` files, so the folder keeps its own.
* Add `FSR Feature` into your URP renderer data.

	<img alt="FSR Feature" src="docs/fsr-feature.png" width="450px">
* Choose **AMD FSR Upscaling** as your Upscaling Filter and turn off MSAA.

	<img alt="Upscaling Filter" src="docs/upscaling-filter.png" width="450px">
* Add `FSR Pass Control` to a `GameObject` that has a camera whose output you want to upscale using FSR.

	<img alt="FSR Pass Control" src="docs/fsr-pass-control.png" width="450px">
* FSR runs before post-processing, where URP runs its own temporal upscaler (STP), so post-processing works on the upscaled image. As with URP's own TAA, it runs on game cameras without XR, camera stacking or hardware dynamic resolution.

## Manually Build the FSR Upscaling Plugin

In the **Quick Integration** section, the FSR Upscaling plugin only supports specified FSR versions. Follow the steps below to manually build the plugin if you want it to support other FSR versions and backends.
* Generate the Visual Studio solution file (.sln) with CMake for the plugin.

	<img alt="CMake" src="docs/cmake.png" width="450px">

	* `FSR_API_INCLUDE_DIR`: FSR API include directory.
	* `FSR_API_LIB_DIR`: FSR link library directory.
	* `FSR_BACKEND`: Set the backend (`dx11`/`dx12`/`vk`/`all`). When set to `all`, the plugin enables all backends it supports.
	* `FSR_VERSION`: Set the FSR version (`fsr2`/`fsr3`/`fsrapi`).
		* `fsr2` supports AMD FSR 2 from [FidelityFX-FSR2](https://github.com/GPUOpen-Effects/FidelityFX-FSR2) (the latest version is [v2.2.1](https://github.com/GPUOpen-Effects/FidelityFX-FSR2/tree/v2.2.1)).
		* `fsr3` supports AMD FSR 3 from release-FSR3 branches of [FidelityFX-SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) (the latest version is [v3.0.4](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/tree/release-FSR3-3.0.4)).
		* `fsrapi` supports AMD FSR from the latest [FidelityFX-SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/tree/main) via the FSR API (FSR 2.3.4, FSR 3.1.6, FSR Upscaling 4.1.2, etc.).
	* `FSR_UNITY_PLUGIN_DST_DIR`: Destination directory for compiled `[FSR_VERSION]_unity_plugin_[FSR_BACKEND][d].dll`. **NOTE!** When `FSR_BACKEND` is set to `all`, the library name will not contain the specific backend.
	* `UNITY_PLUGINAPI_INCLUDE_DIR`: Unity plugin API include directory.

	You can find the backends supported by each FSR version in the table below.

    |        | dx11 | dx12 |  vk  |
    |--------|:----:|:----:|:----:|
    |  fsr2  |   ✓  |   ✓  |   ✓  |
    |  fsr3  |      |   ✓  |      |
    | fsrapi |      |   ✓  |   ✓  |
* Compile the FSR Upscaling plugin via the generated Visual Studio solution file (.sln).
* Copy the generated FSR Upscaling plugin library and the required FSR library to `com.amd.fsr\RunTime\Bin` and change `fsrUnityPluginName` in `com.amd.fsr\RunTime\FSR.cs` to `[FSR_VERSION]_unity_plugin_[FSR_BACKEND][d]`.

	<img alt="FSR Unity Plugin Name" src="docs/fsr-unity-plugin-name.png" width="450px">

### AMD FSR 2 DX11 Backend Patch

To make AMD FSR 2 support DirectX 11, follow the steps below.
* Apply [`0001-fsr-2.2-dx11-backend.patch`](external/AMD/fsr2/0001-fsr-2.2-dx11-backend.patch) to [FidelityFX-FSR2](https://github.com/GPUOpen-Effects/FidelityFX-FSR2) @[v2.2.1](https://github.com/GPUOpen-Effects/FidelityFX-FSR2/tree/v2.2.1).
* Follow the build instruction from [here](https://github.com/GPUOpen-Effects/FidelityFX-FSR2#building-the-sample) to compile the FSR 2 API library.
  * For DirectX 11, you should run `GenerateSolutionDX11.bat` instead of `GenerateSolutions.bat` to get the Visual Studio solution file (.sln).

---
To find out more about AMD FSR Upscaling, please visit our [AMD FSR Upscaling page on GPUOpen](https://gpuopen.com/amd-fsr-upscaling/).

This plugin is developed by AMD and is distributed subject to the MIT license. For more information about the plugin, AMD FSR, or if you have any support questions, please visit [GPUOpen](https://gpuopen.com/).

*The AMD FSR Upscaling plugin for Unity is not sponsored by or affiliated with Unity Technologies or its affiliates. Unity is a trademark or registered trademark of Unity Technologies or its affiliates in the U.S. and elsewhere.*
