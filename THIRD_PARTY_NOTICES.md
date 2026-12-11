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
