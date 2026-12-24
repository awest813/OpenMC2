#include "doctest/doctest.h"

#include "utils/program_files.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

static void set_env(const char* name, const std::string& value)
{
#ifdef PLATFORM_WINDOWS
    _putenv_s(name, value.c_str());
#else
    // like _putenv_s, an empty value removes the variable
    if(value.empty())
        unsetenv(name);
    else
        setenv(name, value.c_str(), 1);
#endif
}

namespace {
struct Restore {
    fs::path dir = fs::current_path();
    ~Restore() {
        fs::current_path(dir);
        set_env("MC2_DATA_DIR", "");
        set_env("APPIMAGE", "");
    }
};
}

TEST_CASE("program_files: finds the game data")
{
    Restore restore;
    const fs::path root = fs::current_path() / "program files";
    fs::remove_all(root);
    for(const char* dir : { "here", "image", "env", "empty" })
        fs::create_directories(root / dir);
    std::ofstream(root / "here" / "system.cfg") << "FITini";
    std::ofstream(root / "image" / "minprefs.cfg") << "FITini";
    std::ofstream(root / "env" / "MISSION.FST") << "x";
    set_env("MC2_DATA_DIR", "");
    set_env("APPIMAGE", "");

    fs::current_path(root / "empty");
    CHECK_FALSE(program_files::enter_data_dir());
    CHECK(fs::equivalent(fs::current_path(), root / "empty"));

    // the directory of the AppImage, if the current one has no data
    set_env("APPIMAGE", (root / "image").generic_string() + "/mc2.AppImage");
    CHECK(program_files::enter_data_dir());
    CHECK(fs::equivalent(fs::current_path(), root / "image"));
    fs::current_path(root / "here");
    CHECK(program_files::enter_data_dir());
    CHECK(fs::equivalent(fs::current_path(), root / "here"));

    // MC2_DATA_DIR goes before all others, and mistakes in it are not hidden by falling back to them
    set_env("MC2_DATA_DIR", (root / "env").string());
    CHECK(program_files::enter_data_dir());
    CHECK(fs::equivalent(fs::current_path(), root / "env"));
    fs::current_path(root / "here");
    set_env("MC2_DATA_DIR", (root / "empty").string());
    CHECK_FALSE(program_files::enter_data_dir());
    CHECK(fs::equivalent(fs::current_path(), root / "here"));
}

TEST_CASE("program_files: files not next to the executable are taken from the current directory")
{
    CHECK(program_files::find("no such file") == "./no such file");
}
