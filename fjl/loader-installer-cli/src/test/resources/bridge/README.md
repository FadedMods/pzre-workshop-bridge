These are official FadedStack cooperation plugin fixtures, not game binaries.

- 1.0.1: previously packaged with FJL 0.5.6; SHA-256 `d57b2eff240b7a8e174f70223e86fa1c3693ce703aa4c37c7291492013715c38`.
- 1.0.2: published bridge 0.4.3 from `FadedMods/faded-mod-installer-cloud`, release `mod-assets-2026-09-28-bridge-0.4.3`; SHA-256 `6ab5752de6426dcfb243078c1506eacdc7d83de7b27f70d9833eba56d564a9de`.
- 1.0.3: Bridge 0.5.8 / FJL 0.6.7 metadata-only update adding 42.22 support;
  SHA-256 `8d796964b5b442f3735fe3f4faf61d289455a6f9ce801191a7e67f4b70504266`.
  Reproduce with `scripts/update-coop-build-support.py` from the official 1.0.2 fixture.

BridgeUpgradeTest uses real released bytes to verify that only the exact obsolete
official plugin is retired, with a backup, when its exact replacement is supplied.
