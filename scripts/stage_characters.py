"""Select the Xbox 360 disc character converters from the pinned GXNova source."""
from pathlib import Path


def _cut(text: str, first: str, after: str) -> str:
    start = text.index(first)
    return text[:start] + text[text.index(after, start):]


def _replace(text: str, old: str, new: str) -> str:
    if old not in text:
        raise ValueError(f"GXNova character source mismatch at {old!r}")
    return text.replace(old, new)


def stage_characters(launcher: Path, out: Path) -> None:
    source = launcher / "modules/guitar_hero"
    target = out / "tracks"
    target.mkdir(exist_ok=True)

    # Use the console's read-only ISO adapter and source table. The desktop
    # dispatcher also installs songs, venues and highways, and replaces live
    # directories. The PS5 installer owns staging and publication instead.
    text = (source / "character_import.cpp").read_text()
    text = text[:text.index("ImportResult ImportCharacters(")] + "}  // namespace launcher\n"
    for header in ("iso", "highway_import", "song_import", "venue_import", "wtde_skin"):
        text = _replace(text, f'#include "{header}.h"\n', "")
    text = _cut(text, "std::string Lower(", "std::string Utf8(")
    text = _cut(text, "// --- sources", "// --- GH III's cast")
    # Aerosmith needs the shared texture budget calculations. Skip the PC
    # character.ini, mesh simplification and custom character processing.
    text = _cut(text, "// The arm chains' roots:", "std::vector<std::string> FitWtdeTextures(")
    text = _cut(text, "ImportResult ImportWtde(", "}  // namespace\n")
    text = _cut(text, "std::map<std::string, ImportResult::LeftOut> ReadWtdeLeftOut(",
                "std::unordered_map<uint32_t, std::string> ReadGameTexts(")
    text = _cut(text, "// A definitions file's blocks", "bool HasGame(")
    # The installed copy of WoR always uses lower-case directory names.
    text = _replace(text, ' / "PAK"', ' / "pak"')
    text = _replace(text, ' / "ZONES"', ' / "zones"')
    text = _replace(text, '  if (!f) throw Failure("cannot write " + Utf8(path));',
                    '  f.close();\n  if (!f) throw Failure("cannot write " + Utf8(path));')
    (target / "gx_disc_characters.inc").write_text(text)
    adapter = Path(__file__).resolve().parents[1] / "src/disc_characters.cpp"
    (target / "character_import.cpp").write_text(adapter.read_text())

    # Disc textures are already binary Xenos data. Keep the Xbox texture
    # sizing, compression and tiling paths without pulling in PC image codecs.
    tex = (source / "xenos_tex.cpp").read_text()
    tex = _replace(tex, "#include <stb_image.h>\n", "")
    tex = _cut(tex, "std::optional<TexLevels> ReadDds(", "TexLevels PictureToDxt(")
    tex = _cut(tex, "std::optional<std::vector<uint8_t>> DecodePng(",
               "std::vector<uint8_t> XenosDictionary(")
    (target / "xenos_tex.cpp").write_text(tex)
