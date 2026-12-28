"""Stage only the disc-based tracklist importer from the pinned GXNova revision."""
from pathlib import Path
from textwrap import indent


def replace(text, old, new):
    if old not in text:
        raise ValueError(f"GXNova source mismatch at {old!r}")
    return text.replace(old, new)


def stage_song_jobs(text):
    # Keep GXNova's conversion routines intact. The chart owns the shared
    # animation state. Each audio file has its own input, output and count.
    text = '#include "gh/import_io.h"\n#include "gh/song_jobs.h"\n' + text
    a = text.index('  std::ofstream f(p, std::ios::binary);', text.index('void WriteFile('))
    b = text.index('  bytes += d.size();', a)
    text = text[:a] + '  gh::install::write_import(p, d);\n' + text[b:]
    loop = '  for (const GhmSong* s : songs) {'
    text = replace(text, loop, '  gh::install::SongJobs jobs(gh::install::song_workers(files));\n' + loop)
    chart = text.index('    if (src->renamed) {', text.index(loop))
    parts = '    for (const char* part : {"1", "2", "3", "preview"}) {\n'
    a = text.index(parts, chart)
    b = text.index('    }\n    const qb::Comp* entry = nullptr;', a)
    task = replace(text[a + len(parts):b], 'result.bytes', 'bytes')
    return (text[:chart] + '    const auto file_bytes = jobs.run([&] {\n' +
            indent(text[chart:a], '  ') +
            '    }, [&](const char* part, uint64_t& bytes) {\n' + task +
            '    });\n    result.bytes += file_bytes;\n' + text[b + len('    }\n'):])


def stage_tracks(launcher: Path, out: Path):
    source = launcher / "modules/guitar_hero"
    target = out / "tracks"
    target.mkdir()
    for name in ["song_import", "gh_formats", "qb_script", "dlc_index"]:
        text = (source / f"{name}.cpp").read_text()
        if name == "song_import":
            # Only the disc conversion entry points are needed. Don't embed
            # supplemental export-pack corrections, charts or DLC resources.
            end = text.index('#include "song_official.inc"')
            # Select the native .note/.perf authoring routines for older
            # discs, without including any export pack data.
            custom = text.index("// --- a song of the player's own ", end)
            after = text.index("// --- the imported songs listed", custom)
            text = text[:end] + text[custom:after] + "\n}  // namespace launcher\n"
            for table in ["Ghm", "Ghvh", "Ghsh"]:
                text = replace(text, f"&{table}OfficialTable", "&NoOfficialTable")
            text = replace(text, ' / "PAK" / ', ' / "pak" / ')
            text = stage_song_jobs(text)
        elif name == "gh_formats":
            text = replace(text, '#include <stb_image.h>', '''#define STB_IMAGE_STATIC
#define STBI_ONLY_ZLIB
#define STBI_SUPPORT_ZLIB
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>''')
        elif name == "qb_script":
            # Use the same bounded float parser as the game code. PS5
            # libc++ has integral from_chars, but not the floating overload.
            title = (out / "src/qb_script.cpp").read_text()
            start, end = 'std::optional<uint32_t> ParseFloat(', 'bool IsFloatWord('
            text = ('#include <cstdlib>\n#include <cerrno>\n' + text[:text.index(start)]
                    + title[title.index(start):title.index(end, title.index(start))]
                    + text[text.index(end, text.index(start)):])
        elif name == "dlc_index":
            text = replace(text, ' / "PAK";', ' / "pak";')
            text = replace(text, 'std::to_string(time)', 'std::to_string(static_cast<int64_t>(time))')
            # Write the replacement into the installer's staging area.
            # A failed merge cannot discard a player's current working index.
            text = replace(text, 'const fs::path folder = DlcFolder(exe_dir) / kDlcIndexFolder;',
                           '''const fs::path live = DlcFolder(exe_dir) / kDlcIndexFolder;
  const fs::path folder = exe_dir / ".install" / kDlcIndexFolder;''')
            text = replace(text, 'fs::exists(folder / ', 'fs::exists(live / ')
            text = replace(text, 'ReadText(folder / "sources.txt")', 'ReadText(live / "sources.txt")')
            text = replace(text, '  if (!out) throw std::runtime_error("not written:', '  out.close();\n  if (!out) throw std::runtime_error("not written:')
        (target / f"{name}.cpp").write_text(text)
