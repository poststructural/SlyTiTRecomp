#pragma once
#include <filesystem>
/* This session's own log, <data>\logs\sly4_<start>.log, with everything the game prints. Started with its output going to a file
 * or a pipe, that is the log (the test runs and the play files), unless RecompLauncher started it: then the game has its own log too,
 * and the launcher's copy goes on getting the same text. The newest ten sessions are kept. */
void open_log(const std::filesystem::path& data, bool launcher);
