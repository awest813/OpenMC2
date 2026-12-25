#ifndef PROGRAM_FILES_H
#define PROGRAM_FILES_H

#include <string>
#include <vector>

// The game consists of two parts which can be in different places: what comes with the executable (shaders,
// resource library), and the game data, which all other relative paths refer to.
namespace program_files {

// Path of a file that comes with the executable: next to it, or else in the current directory
std::string find(const char* name);

// The path as it is spelled on the disk where that depends on the case, or unchanged if there is no such file
std::string find_ignoring_case(const std::string& path);

// true if the directory (ending with a separator, or empty for the current one) has the game's configuration
bool is_data_dir(const std::string& dir);

// Where the game data may be, best first: MC2_DATA_DIR (nothing else is tried if it is set), the current
// directory, next to the AppImage, next to the executable
std::vector<std::string> data_dir_candidates();

// Makes the first of them which has game data the current directory. Returns false if there is none
bool enter_data_dir();

// Shows a message box, and prints the text for those who start the game from a terminal
void show_error(const char* title, const char* text);

} // namespace program_files

#endif // PROGRAM_FILES_H
