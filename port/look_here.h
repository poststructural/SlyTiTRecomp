#pragma once
#include <filesystem>
void look_here_start(const std::filesystem::path& home, const std::filesystem::path& data);      /* before the engine reads its variables */
void look_here_mark(int n);                                                                      /* F9, the n-th of this session */
