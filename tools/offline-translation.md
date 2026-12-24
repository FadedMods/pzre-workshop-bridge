# Offline translation preview

The preview folder contains the launcher and its adjacent offline directory. Keep these together. Launching a non-English profile starts a separate CPU process with the selected local model. The process watches the game PID and exits with it. English launches and installations without the companion retain the original behavior.

The 1b6561cfb renderer and Lua mod drawing and measurement paths query a bounded, in-memory cache. The game keeps displaying the original text until a result is ready. The worker processes new strings through shared memory. It has no translation web service, saved text history, or network requirement. Every game process has its own channel. The bridge uses no screen OCR.

## Local staging

Use Windows x64 Python 3.12. Place the official python-3.12.10-embed-amd64.zip from python.org in .work/python-embed.zip. The Argos Translate archives listed in offline-packs.json go into .work/offline-models. Each en_xx-version.zip corresponds to https://argos-net.com/v1/translate-en_xx-version.argosmodel. The manifest pins the local file digests. To prepare the companion dependencies and rebuild, run the following from the repository root in PowerShell.

```powershell
python -m pip install --only-binary=:all: --target .work/translation-libs ctranslate2==4.9.4 sentencepiece==0.2.3 lingua-language-detector==2.2.0 numpy==2.5.5 pyyaml==6.0.5
python -B tools/stage_offline.py dist/language-preview
.\dist\language-preview\offline\python.exe -I -B tests/offline_translation.py
```

The normal build also accepts -WithOfflineTranslation to stage the companion after compilation. Verify package licenses and model redistribution terms before distributing. This is a local preview.

## Coverage

The offline worker handles likely English display strings, including hardcoded Lua draw commands. Unknown words, short labels, non-ASCII or mixed-language strings, embedded formatting and rapidly changing text can be skipped or mistranslated. Literal dictionary entries take precedence in the native renderer. Text already baked into images, speech, and renderers bypassing these functions are outside this path. The language detector cannot reliably distinguish all names and short text. The test fixture in tests/OfflineTooltipProbe.lua uses the Lua post-draw event and can be passed to runtime-config with --lua on a disposable installation.
