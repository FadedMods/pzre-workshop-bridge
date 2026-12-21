# Third-party notices

## In the launcher

**Lua 5.4.9.** Copyright (C) 1994-2026 Lua.org, PUC-Rio. MIT license, in [native/third_party/lua/LICENSE.txt](native/third_party/lua/LICENSE.txt). Modified to match Project Zomboid's Kahlua; [PROVENANCE.txt](native/third_party/lua/PROVENANCE.txt) lists the changes.

**Faded Java Loader 0.6.19** by FadedMods is embedded in the launcher. Its JAR carries the notices of the libraries it bundles:

| Library | License |
| --- | --- |
| ZombieBuddy compatibility API, by Andrey "Zed" Zaikin | MIT |
| Sponge Mixin | MIT |
| ASM | BSD-3-Clause |
| Byte Buddy | Apache-2.0 |
| Gson, Guava, Error Prone annotations | Apache-2.0 |

## In the source only

**Vulkan headers.** Copyright 2015-2026 The Khronos Group Inc. Apache-2.0, in [native/third_party/vulkan/LICENSE.txt](native/third_party/vulkan/LICENSE.txt). Used to compile; not shipped as separate files.

## Not included

Project Zomboid is by The Indie Stone. PZ: RE is by its authors. Neither game's files are part of this repository or its releases. The launcher reads them from the player's own installs at run time. The Java classes under `native/java/zombie` are independently written stand-ins that mods compile and link against, not copies of the game's classes.

## Offline translation

The Windows bundle includes CPython 3.12.10 and its LICENSE.txt. Libraries under offline/libs include NumPy, PyYAML, Lingua, CTranslate2 (OpenNMT, MIT) and SentencePiece (Google, Apache 2.0). See their dist-info directories and assets/offline-notices. CTranslate2 uses the bundled Intel OpenMP runtime. Only CPU inference is enabled.

Model files and tokenizers come from the [Argos Translate package index](https://github.com/argosopentech/argospm-index) and [Argos Translate](https://github.com/argosopentech/argos-translate/issues/533). The package versions are English to Russian 1.9, Polish 1.9, Chinese 1.9, German 1.3 and Spanish 1.0. The bundle omits the Stanza pipeline and retains supplied metadata and model README files. Credit to Argos Open Tech, OPUS and the OPUS-MT authors Jörg Tiedemann and Santhosh Thottingal. See tools/offline-packs.json for source hashes.
