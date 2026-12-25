OpenMC2 - an open source engine for MechCommander 2

This package has the program only. The files of the game are needed as well: system.cfg and the other
*.cfg files, the *.fst files, and the "data" and "assets" folders. "Building data" in BUILD-WIN.md and in
BUILD-LINUX.md on https://github.com/awest813/OpenMC2 tell how to make them.


Windows
  Extract everything in this zip file into the folder with the game files and start mc2.exe.

Linux (AppImage)
  Put the AppImage into the folder with the game files, make it executable (chmod +x) and start it.

Instead of moving files, the environment variable MC2_DATA_DIR can be set to the folder with the game files.

The first start only checks the graphics card and ends. Start the game again after that.
A graphics card and driver with OpenGL 3.3 are needed.

Settings and save games are kept in .mechcommander2 in your home folder (%USERPROFILE% on Windows).

"mc2 --version" shows the version, and where the program finds its files and the game data.

The licenses folder has the licenses of the program (EULA.txt: the original code by Microsoft, license.txt:
the port) and of the libraries that come with it. The source code is on the page given above.
