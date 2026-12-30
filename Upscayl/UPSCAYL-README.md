Upscayl engine for the built-in AI upscale in DDSConv
====================================================

upscayl-bin.exe  Upscayl upscaler engine (ncnn + Vulkan), from
                 https://github.com/upscayl/upscayl-ncnn
vcomp140.dll     Visual C++ OpenMP runtime needed by the engine
models\          ncnn models (.param and .bin). To add a model, put its
                 .param and .bin files here; DDSConv lists them in the
                 Model list.

Source: https://github.com/upscayl/upscayl
Upscayl is licensed under AGPL-3.0 (LICENSE-Upscayl.txt).
The models come from Real-ESRGAN (BSD-3-Clause, LICENSE-Real-ESRGAN.txt).

Keep this folder next to DDSConv.exe. The engine needs a graphics card
and driver with Vulkan support.
