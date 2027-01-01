#pragma once
#include <filesystem>
#include <string>
/* The folder the engine keeps its compiled shaders and its list of pipelines in: shader_cache in the data folder. They are
 * of one program: when `program` is not the one that made them, they are removed first. "" when the folder cannot be written. */
std::string shader_cache_folder(const std::filesystem::path& data, const std::string& program);
std::string program_id();       /* of the exe that is running: when it was linked, and its size */
