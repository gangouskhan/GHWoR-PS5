// The GXNova conversion routines in this translation unit are private to
// character_import.cpp. scripts/stage_characters.py selects them at build time.
// Includes code from GXNova Launcher, Copyright (c) 2026 Gustavo Garcia and the GXNova Launcher contributors: https://github.com/ElGuslml/GXNovaLauncher
#include "gx_disc_characters.inc"

namespace launcher {
ImportResult ImportCharacters(SourceGame game, const SourceFiles& files, const std::filesystem::path& wor_archives,
                              const std::filesystem::path& pack_dir, const ImportTexts& texts,
                              const std::function<void(int, int)>& progress, const std::atomic<bool>* cancel,
                              const ImportWhat& what) {
  namespace fs = std::filesystem;
  ImportResult result;
  try {
    const auto& games = SourceGames();
    const auto info = std::find_if(games.begin(), games.end(), [game](const auto& g) { return g.game == game; });
    if (info == games.end() || game == SourceGame::kGhwtde) throw Failure("Unsupported character disc");
    if (!what.characters || what.venues || what.highways || what.songs || what.instruments)
      throw Failure("Expected a character-only import");
    // This is the installer's private staging directory. Never replace or
    // remove an existing mod, even if conversion fails halfway through.
    if (fs::is_symlink(pack_dir) || !fs::is_directory(pack_dir) || !fs::is_empty(pack_dir))
      throw Failure("Expected an empty character staging folder");
    if (!HasGame(files, game)) throw Failure("Missing character files on the disc");

    switch (game) {
      case SourceGame::kGh3:
      case SourceGame::kGha:
        result = ImportGh3(files, wor_archives, pack_dir, texts, progress, cancel,
                           game == SourceGame::kGha ? kGhaGame : kGh3Game);
        break;
      case SourceGame::kGhwt:
      case SourceGame::kGhm:
      case SourceGame::kGhvh:
      case SourceGame::kGhsh:
        result = ImportWt(game == SourceGame::kGhwt ? kGhwt : game == SourceGame::kGhm ? kGhm :
                          game == SourceGame::kGhvh ? kGhvh : kGhsh,
                          files, wor_archives, pack_dir, texts, progress, cancel, what);
        break;
      case SourceGame::kGh5:
      case SourceGame::kBh:
        result = ImportGh5(game, files, wor_archives, pack_dir, texts, progress, cancel, what);
        break;
      default: throw Failure("Unsupported character disc");
    }

    if (!result.characters) throw Failure("No characters converted");
    const std::string toml = std::string("format = 1\nid = \"imported-") + info->id +
        "\"\nname = \"" + info->name + ": Characters\"\nversion = \"1\"\nauthor = \"RecompLauncher\"\n"
        "description = \"Characters imported from the player's own copy of " + info->name +
        ".\"\ntitle_id = \"41560883\"\n";
    WriteFile(pack_dir / "mod.toml", toml);
    WriteImportVersions(pack_dir, game, std::array{ImportKind::kCharacters});
    const auto versions = ReadImportVersions(pack_dir);
    const auto version = versions.find(ImportKindName(ImportKind::kCharacters));
    if (version == versions.end() || version->second != ImporterVersion(game, ImportKind::kCharacters))
      throw Failure("Cannot save character import version");
    result.ok = true;
  } catch (const std::exception& e) {
    result.ok = false;
    result.error = e.what();
  }
  return result;
}
}  // namespace launcher
