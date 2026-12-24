# What a player needs, without the game data. All of it goes into one directory:
#   cmake --install <build dir> --component game --prefix <directory>
#   cpack --config <build dir>/CPackConfig.cmake        makes a zip file of it (used for Windows)
# packaging/make_appimage.sh makes an AppImage of it.
set(CMAKE_INSTALL_DEFAULT_COMPONENT_NAME game)

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(MC2RES_TARGET mc2res_64)
else()
    set(MC2RES_TARGET mc2res_32)
endif()

install(TARGETS mc2 ${MC2RES_TARGET} RUNTIME DESTINATION . LIBRARY DESTINATION . COMPONENT game)
install(DIRECTORY shaders DESTINATION . COMPONENT game)
install(FILES packaging/README.txt DESTINATION . COMPONENT game)
install(FILES EULA.txt license.txt DESTINATION licenses COMPONENT game)

if(WIN32)
    # vcpkg copies the DLLs next to the executable
    install(DIRECTORY "$<TARGET_FILE_DIR:mc2>/" DESTINATION . COMPONENT game FILES_MATCHING PATTERN "*.dll")
    # the Visual C++ runtime, so that players don't have to install it
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT game)
    include(InstallRequiredSystemLibraries)
    # licenses of the libraries
    file(GLOB MC2_LIBRARY_LICENSES "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/*/copyright")
    foreach(license ${MC2_LIBRARY_LICENSES})
        get_filename_component(library "${license}" DIRECTORY)
        get_filename_component(library "${library}" NAME)
        if(NOT library MATCHES "^vcpkg-")
            install(FILES "${license}" DESTINATION licenses COMPONENT game RENAME "${library}.txt")
        endif()
    endforeach()
    set(MC2_PACKAGE_SYSTEM windows-x64)
    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(MC2_PACKAGE_SYSTEM windows-x86)
    endif()
else()
    string(TOLOWER "${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}" MC2_PACKAGE_SYSTEM)
endif()

set(CPACK_GENERATOR ZIP)
set(CPACK_PACKAGE_NAME openmc2)
set(CPACK_PACKAGE_VERSION "${MC2_VERSION_USED}")
set(CPACK_PACKAGE_FILE_NAME "openmc2-${MC2_VERSION_USED}-${MC2_PACKAGE_SYSTEM}")
set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};mc2;game;/")
set(CPACK_VERBATIM_VARIABLES ON)
include(CPack)
