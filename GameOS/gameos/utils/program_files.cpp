#include "utils/program_files.h"

#include <SDL2/SDL.h>

#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/stat.h>
#ifdef PLATFORM_WINDOWS
#include <direct.h>
#define chdir _chdir
#else
#include <dirent.h>
#include <strings.h>
#include <unistd.h>
#endif

namespace program_files {

static bool exists(const std::string& path)
{
    struct stat st;
    return 0 == stat(path.c_str(), &st);
}

static const std::string& exe_dir()
{
    static std::string dir;
    static bool initialized = false;
    if(!initialized) {
        initialized = true;
        if(char* base = SDL_GetBasePath()) {
            dir = base; // ends with a separator
            SDL_free(base);
        }
    }
    return dir;
}

std::string find(const char* name)
{
    const std::string path = exe_dir() + name;
    return exists(path) ? path : std::string("./") + name;
}

bool is_data_dir(const std::string& dir)
{
    static const char* const names[] = { "system.cfg", "minprefs.cfg", "mission.fst" };
    for(const char* name : names) {
        if(exists(dir + name))
            return true;
    }
#ifndef PLATFORM_WINDOWS
    // like all game data, these may be in any case
    if(DIR* d = opendir(dir.empty() ? "." : dir.c_str())) {
        bool found = false;
        while(const dirent* entry = readdir(d)) {
            for(const char* name : names)
                found |= 0 == strcasecmp(entry->d_name, name);
        }
        closedir(d);
        return found;
    }
#endif
    return false;
}

std::vector<std::string> data_dir_candidates()
{
    std::vector<std::string> dirs;
    const char* env = getenv("MC2_DATA_DIR");
    if(env && env[0]) {
        dirs.push_back(std::string(env) + "/");
        return dirs;
    }
    dirs.push_back("");
    // set by the AppImage runtime, the executable itself is in a read-only image
    const char* appimage = getenv("APPIMAGE");
    if(appimage) {
        const std::string path = appimage;
        const size_t slash = path.rfind('/');
        if(slash != std::string::npos)
            dirs.push_back(path.substr(0, slash + 1));
    }
    if(!exe_dir().empty())
        dirs.push_back(exe_dir());
    return dirs;
}

bool enter_data_dir()
{
    for(const std::string& dir : data_dir_candidates()) {
        if(is_data_dir(dir))
            return dir.empty() || 0 == chdir(dir.c_str());
    }
    return false;
}

void show_error(const char* title, const char* text)
{
    fprintf(stderr, "%s: %s\n", title, text);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, text, NULL);
}

} // namespace program_files
