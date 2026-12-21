"""Run with dist/language-preview/offline/python.exe -I -B tests/offline_translation.py."""
from worker import Translator, CODES, ROOT
from pathlib import Path
import re

fixture = Path(__file__).with_name("OfflineTooltipProbe.lua").read_text(encoding="utf8")
phrases = re.findall(r'line\("([^"]+)"', fixture)
assert len(phrases) == 4
for code in CODES:
    model = Translator(code)
    for text in phrases:
        result = model.translate(text)
        assert result.strip() and result != text and "▁" not in result, (code, text)
        assert re.findall(r"\d+", result) == re.findall(r"\d+", text)
        count = model.phrase.cache_info().hits
        assert result == model.translate(text)
        assert model.phrase.cache_info().hits > count
    for identifier in ("Base.WaterBottle", "UI_Test_Mod", "https://example.org/Path",
                       r"C:\Games\Save", "12 / 20", "42.23.0", "<LINE>", "[CTRL]", "{player}", "%1"):
        assert model.translate(identifier) == identifier, (code, identifier)
    mixed = model.translate("Repair cost: %1 <LINE> {player} [CTRL] Base.Hammer")
    assert all(key in mixed for key in ("%1", "<LINE>", "{player}", "[CTRL]", "Base.Hammer"))
    assert "Repair cost" not in mixed
    print(code, "passed")
