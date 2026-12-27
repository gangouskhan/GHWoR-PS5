#pragma once
#include "gh/installer.h"
namespace launcher { class SourceFiles; }

namespace gh::legacy {
// One complete disc per source folder, separate from the stock DLC index.
int import_disc(const launcher::SourceFiles& files, const install::Tracklist& game,
                const install::Path& stage, const install::Notify& notify);
}
