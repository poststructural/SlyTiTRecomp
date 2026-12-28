#pragma once
#include <string>
/* First thing in main: the log, the folders, the command line and settings.ini (docs/settings.md). `elf` is the game's
 * program. Returns -1 to go on, else the process's exit code. */
int start_up(int argc, char** argv, std::string& elf);
/* A message box with the text and where the log is; the text goes to the log too. Returns the exit code for "could not start". SLY4_NO_BOX=1: no box. */
int start_fault(const std::string& text);
std::string log_path();
void fps_counter(bool on);      /* fps_counter.cpp */
