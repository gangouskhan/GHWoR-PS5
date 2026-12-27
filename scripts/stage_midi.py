"""Reuse GXNova's timing and WoR note writers for Guitar Hero II disc charts."""
from pathlib import Path


def stage_midi(launcher: Path, out: Path) -> None:
    text = (launcher / "modules/guitar_hero/clonehero_import.cpp").read_text()
    target = out / "tracks"
    target.mkdir(exist_ok=True)

    def part(first, after):
        start = text.index(first)
        return text[start:text.index(after, start)]

    # The disc uses different chord, HOPO and star power rules from Clone Hero.
    # Keep the shared tick conversion and .note serialization only.
    code = (part("struct Tempo {", "// A part: each difficulty")
            + part("int64_t Round(double", "// The drums' notes as the game's")
            + part("CustomSection StarPower(", "// tap_spans:"))
    (target / "gx_gh2_midi.inc").write_text(code)
    adapter = Path(__file__).resolve().parents[1] / "src/gh2_midi.cpp"
    (target / "gh2_midi.cpp").write_text(adapter.read_text())
