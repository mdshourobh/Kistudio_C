# KiStudio shell: ribbon UI, single-workspace document tabs, layer tabs and theme layered
# on top of the stock KiCad programs.
#
# Everything in this directory is additive.  The upstream targets are extended (one static
# library, one compile definition, a few extra sources) and never redefined, so a build
# with -DKISTUDIO_UI=OFF is stock KiCad.

# KiStudio's version: written once, in the file VERSION.txt, and taken from there by the
# programs (kistudio_version.h), the Linux launcher, the packages and the installers.
# KiCad's own version string gets it through KICAD_VERSION_EXTRA, which the build scripts
# set as "kistudio-<version>" (it is read before this directory is).
file( STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/VERSION.txt KISTUDIO_VERSION LIMIT_COUNT 1 )
string( STRIP "${KISTUDIO_VERSION}" KISTUDIO_VERSION )
set_property( DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/VERSION.txt )
configure_file( shell/kistudio_version.h.in ${CMAKE_BINARY_DIR}/kistudio_version.h @ONLY )
message( STATUS "KiStudio version: ${KISTUDIO_VERSION}" )

if( NOT "${KICAD_VERSION_EXTRA}" STREQUAL "kistudio-${KISTUDIO_VERSION}" )
    message( WARNING "KICAD_VERSION_EXTRA is \"${KICAD_VERSION_EXTRA}\"; for this KiStudio it is "
                     "\"kistudio-${KISTUDIO_VERSION}\" (the build scripts set it from kistudio/VERSION)." )
endif()

# wxRibbon is part of wxWidgets but is not one of the components KiCad links.
find_package( wxWidgets ${wxWidgets_REQ_VERSION} COMPONENTS ribbon REQUIRED )
set( KISTUDIO_WX_RIBBON_LIBRARIES ${wxWidgets_LIBRARIES} )

include_directories( BEFORE ${INC_BEFORE} )
include_directories( ${INC_AFTER} )

# The part of the shell that is the same for every program: it only needs KiCad's common
# frame, action and bitmap interfaces.
add_library( kistudio_shell STATIC
    shell/kistudio_canvas.cpp
    shell/kistudio_dialog_dock.cpp
    shell/kistudio_input.cpp
    shell/kistudio_ribbon.cpp
    shell/kistudio_search.cpp
    shell/kistudio_theme.cpp
    shell/kistudio_update.cpp
    shell/kistudio_view3d.cpp
    shell/kistudio_workspace.cpp
    )

target_include_directories( kistudio_shell PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} )

# Hosting the editors inside one workspace window is platform code.  Where there is no
# implementation the stubs make the shell fall back to stacked windows.
set( KISTUDIO_EMBED_BACKEND "none" )

if( UNIX AND NOT APPLE )
    find_package( PkgConfig )

    if( PKG_CONFIG_FOUND )
        pkg_check_modules( KISTUDIO_GTK3 gtk+-3.0 )
        pkg_check_modules( KISTUDIO_X11 x11 )
    endif()

    if( KISTUDIO_GTK3_FOUND AND KISTUDIO_X11_FOUND )
        set( KISTUDIO_EMBED_BACKEND "gtk" )
    endif()
endif()

if( WIN32 )
    set( KISTUDIO_EMBED_BACKEND "win" )
endif()

message( STATUS "KiStudio workspace embedding backend: ${KISTUDIO_EMBED_BACKEND}" )

if( KISTUDIO_EMBED_BACKEND STREQUAL "win" )
    target_sources( kistudio_shell PRIVATE shell/kistudio_embed_win.cpp )
elseif( KISTUDIO_EMBED_BACKEND STREQUAL "gtk" )
    target_sources( kistudio_shell PRIVATE shell/kistudio_embed_gtk.cpp )
    target_include_directories( kistudio_shell SYSTEM PRIVATE
            ${KISTUDIO_GTK3_INCLUDE_DIRS}
            ${KISTUDIO_X11_INCLUDE_DIRS} )
    target_compile_options( kistudio_shell PRIVATE
            ${KISTUDIO_GTK3_CFLAGS_OTHER}
            ${KISTUDIO_X11_CFLAGS_OTHER} )
    target_link_libraries( kistudio_shell PRIVATE
            ${KISTUDIO_GTK3_LIBRARIES}
            ${KISTUDIO_X11_LIBRARIES} )
else()
    target_sources( kistudio_shell PRIVATE shell/kistudio_embed_none.cpp )
endif()

# The library is linked into the editors' shared modules.
set_target_properties( kistudio_shell PROPERTIES POSITION_INDEPENDENT_CODE ON )

target_link_libraries( kistudio_shell
    PUBLIC
        common
        kicommon
        kiplatform
        ${KISTUDIO_WX_RIBBON_LIBRARIES}
    )

# PCB editor: the shell plus the layer tabs, which need pcbnew headers.
set( KISTUDIO_PCB_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/shell/kistudio_shell_pcb.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/pcb/kistudio_design_browser.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/pcb/kistudio_layer_tabs.cpp
    )

target_sources( pcbnew_kiface_objects PRIVATE ${KISTUDIO_PCB_SRCS} )

# The shell sources do not rely on KiCad's precompiled header set.
set_source_files_properties( ${KISTUDIO_PCB_SRCS}
    TARGET_DIRECTORY pcbnew_kiface_objects
    PROPERTIES SKIP_PRECOMPILE_HEADERS ON
    )

target_include_directories( pcbnew_kiface_objects PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} )
target_compile_definitions( pcbnew_kiface_objects PRIVATE KISTUDIO_UI )
target_link_libraries( pcbnew_kiface PRIVATE kistudio_shell )

# Schematic editor: the shell plus showing the sheet of a file, which needs eeschema headers.
set( KISTUDIO_SCH_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/shell/kistudio_shell_sch.cpp
    )

target_sources( eeschema_kiface_objects PRIVATE ${KISTUDIO_SCH_SRCS} )

set_source_files_properties( ${KISTUDIO_SCH_SRCS}
    TARGET_DIRECTORY eeschema_kiface_objects
    PROPERTIES SKIP_PRECOMPILE_HEADERS ON
    )

target_include_directories( eeschema_kiface_objects PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} )
target_compile_definitions( eeschema_kiface_objects PRIVATE KISTUDIO_UI )
target_link_libraries( eeschema_kiface PRIVATE kistudio_shell )

# Project manager.  The upstream target uses the plain link signature, so this does too.
target_include_directories( kicad PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} )
target_compile_definitions( kicad PRIVATE KISTUDIO_UI )
target_link_libraries( kicad kistudio_shell )

# 3D viewer.  It is a static library inside the pcbnew and cvpcb modules; declaring the
# dependency here carries the shell into both.
target_compile_definitions( 3d-viewer PRIVATE KISTUDIO_UI )
target_link_libraries( 3d-viewer PRIVATE kistudio_shell )

# The selection of the PCB editor drawn in the 3D view; it needs the 3D viewer's headers
# and OpenGL loader, so it is built as part of that library.
set( KISTUDIO_3D_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/shell/kistudio_selection3d.cpp )
target_sources( 3d-viewer PRIVATE ${KISTUDIO_3D_SRCS} )
set_source_files_properties( ${KISTUDIO_3D_SRCS}
    TARGET_DIRECTORY 3d-viewer
    PROPERTIES SKIP_PRECOMPILE_HEADERS ON
    )
target_include_directories( 3d-viewer PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} )

# KiCad's other editors and tools as tabs of the workspace.  The symbol editor and the
# footprint editor are part of the schematic and PCB modules above.  The Gerber viewer,
# the drawing sheet editor and the calculator are modules of their own, which the project
# manager can load instead of starting them as separate programs.
target_include_directories( gerbview_kiface_objects PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} )
target_compile_definitions( gerbview_kiface_objects PRIVATE KISTUDIO_UI )
target_link_libraries( gerbview_kiface PRIVATE kistudio_shell )

# These two upstream targets use the plain link signature.
target_include_directories( pl_editor_kiface PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} )
target_compile_definitions( pl_editor_kiface PRIVATE KISTUDIO_UI )
target_link_libraries( pl_editor_kiface kistudio_shell )

target_include_directories( pcb_calculator_kiface PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} )
target_compile_definitions( pcb_calculator_kiface PRIVATE KISTUDIO_UI )
target_link_libraries( pcb_calculator_kiface kistudio_shell )

# The image converter.  KiCad builds it as a program only; its sources already have what a
# module needs (bitmap2cmp_main.cpp), and KiCad already knows the module by this name, so
# the same sources are built once more as "_bitmap2component.kiface".  The program itself
# is not changed.
set( KISTUDIO_BITMAP2COMPONENT_DIR ${CMAKE_SOURCE_DIR}/bitmap2component )

add_library( kistudio_bitmap2component_kiface MODULE
    ${KISTUDIO_BITMAP2COMPONENT_DIR}/bitmap2cmp_control.cpp
    ${KISTUDIO_BITMAP2COMPONENT_DIR}/bitmap2cmp_frame.cpp
    ${KISTUDIO_BITMAP2COMPONENT_DIR}/bitmap2cmp_main.cpp
    ${KISTUDIO_BITMAP2COMPONENT_DIR}/bitmap2cmp_panel.cpp
    ${KISTUDIO_BITMAP2COMPONENT_DIR}/bitmap2cmp_panel_base.cpp
    ${KISTUDIO_BITMAP2COMPONENT_DIR}/bitmap2cmp_settings.cpp
    ${KISTUDIO_BITMAP2COMPONENT_DIR}/bitmap2component.cpp
    )

set_target_properties( kistudio_bitmap2component_kiface PROPERTIES
    OUTPUT_NAME     bitmap2component
    PREFIX          ${KIFACE_PREFIX}
    SUFFIX          ${KIFACE_SUFFIX}
    )

# The module's entry point is in bitmap2cmp_main.cpp; export it.
set_source_files_properties( ${KISTUDIO_BITMAP2COMPONENT_DIR}/bitmap2cmp_main.cpp PROPERTIES
    COMPILE_DEFINITIONS "BUILD_KIWAY_DLL;COMPILING_DLL"
    )

target_include_directories( kistudio_bitmap2component_kiface PRIVATE
    ${KISTUDIO_BITMAP2COMPONENT_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}
    )
target_compile_definitions( kistudio_bitmap2component_kiface PRIVATE BITMAP_2_CMP KISTUDIO_UI )
target_link_libraries( kistudio_bitmap2component_kiface PRIVATE
    common
    kicommon
    ${wxWidgets_LIBRARIES}
    potrace
    kistudio_shell
    )

install( TARGETS kistudio_bitmap2component_kiface
    DESTINATION ${KICAD_KIFACE}
    COMPONENT binary
    )


# The About box and the first-run set-up carry the shell's name (shell/kistudio_brand.h,
# which has no code to link).  Only those two sources of KiCad's common library are built
# with the hooks.
set( KISTUDIO_BRANDED_SRCS
    ${CMAKE_SOURCE_DIR}/common/dialog_about/dialog_about.cpp
    ${CMAKE_SOURCE_DIR}/common/startwizard/startwizard.cpp
    )

set_property( SOURCE ${KISTUDIO_BRANDED_SRCS}
              TARGET_DIRECTORY common
              APPEND PROPERTY COMPILE_DEFINITIONS KISTUDIO_UI )
set_property( SOURCE ${KISTUDIO_BRANDED_SRCS}
              TARGET_DIRECTORY common
              APPEND PROPERTY INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR} )

# What the shell adds to an installation: its launcher next to KiCad's programs, its icon
# where the workspace window looks for it, and the pieces a package puts on the desktop
# (menu entry, icons).  KiCad's own programs are installed under their own names.
# The launcher is a shell script that prepares a Linux session; Windows starts kicad.exe.
if( NOT WIN32 )
    install( PROGRAMS scripts/kistudio DESTINATION ${KICAD_BIN} )
endif()

install( FILES
    resources/kistudio_16.png
    resources/kistudio_24.png
    resources/kistudio_32.png
    resources/kistudio_48.png
    resources/kistudio_64.png
    resources/kistudio_128.png
    resources/kistudio_256.png
    DESTINATION ${KICAD_DATA}/resources/kistudio )

install( FILES
    VERSION.txt
    resources/kistudio.desktop
    resources/kistudio.ico
    resources/kistudio_48.png
    resources/kistudio_64.png
    resources/kistudio_128.png
    resources/kistudio_256.png
    README.md
    DESTINATION share/kistudio )


# Windows: KiStudio's icon on kicad.exe, the program a KiStudio installation is started
# with, so that Explorer, the taskbar and Alt+Tab show KiStudio and not KiCad.  The
# program keeps KiCad's name, version information and file icons.
#
# A program's resources are compiled as one file (icons compiled separately would number
# their images alike), so kicad.exe gets a resource file that has the icon and then
# includes KiCad's own kicad.rc, in place of kicad.rc.
if( MSVC )
    set( KISTUDIO_ICON_FILE ${CMAKE_CURRENT_SOURCE_DIR}/resources/kistudio.ico )
    set( KISTUDIO_INCLUDED_RC "" )
    configure_file( packaging/windows/kistudio-icon.rc.in
                    ${CMAKE_CURRENT_BINARY_DIR}/kistudio-icon.rc @ONLY )

    set( KISTUDIO_INCLUDED_RC "#include \"${CMAKE_SOURCE_DIR}/resources/msw/kicad.rc\"" )
    configure_file( packaging/windows/kistudio-icon.rc.in
                    ${CMAKE_CURRENT_BINARY_DIR}/kistudio-kicad.rc @ONLY )

    get_target_property( KISTUDIO_KICAD_SOURCES kicad SOURCES )
    list( REMOVE_ITEM KISTUDIO_KICAD_SOURCES ${CMAKE_SOURCE_DIR}/resources/msw/kicad.rc )
    list( APPEND KISTUDIO_KICAD_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/kistudio-kicad.rc )
    set_property( TARGET kicad PROPERTY SOURCES ${KISTUDIO_KICAD_SOURCES} )

    # On a PC with two graphics processors, the more capable one draws KiStudio.
    target_sources( kicad PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/gpu_preference.c )
endif()


# Windows: Python packages installed for KiCad (pip from the KiCad Command Prompt, the
# Python parts of plugins such as KiKit's backend) are in Documents\KiCad\<series>\3rdparty;
# KiCad's own installer makes its Python look there, and so does this file.
if( MSVC )
    install( FILES packaging/windows/sitecustomize.py DESTINATION ${KICAD_BIN}/Lib/site-packages )
endif()


# Windows: the folder that goes on the PATH.  bin\ holds python.exe and the libraries of the
# dependencies beside KiCad's programs; cmd\ holds a small program for each of KiCad's
# commands that starts the one in bin\ (packaging/windows/shim.c).
if( MSVC )
    foreach( kind console window )
        add_executable( kistudio_shim_${kind} packaging/windows/shim.c )

        # No C run-time library: the shim needs nothing beside itself.
        target_compile_options( kistudio_shim_${kind} PRIVATE /GS- )
        target_link_options( kistudio_shim_${kind} PRIVATE /NODEFAULTLIB /ENTRY:ShimMain )
        target_link_libraries( kistudio_shim_${kind} PRIVATE kernel32 user32 )
    endforeach()

    target_link_options( kistudio_shim_console PRIVATE /SUBSYSTEM:CONSOLE )
    target_link_options( kistudio_shim_window PRIVATE /SUBSYSTEM:WINDOWS )

    # The commands that open a window show KiStudio's icon too.
    target_sources( kistudio_shim_window PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/kistudio-icon.rc )

    foreach( command kicad-cli dxf2idf idf2vrml idfcyl idfrect )
        install( PROGRAMS $<TARGET_FILE:kistudio_shim_console> DESTINATION cmd RENAME ${command}.exe )
    endforeach()

    foreach( command kicad eeschema pcbnew gerbview pl_editor pcb_calculator bitmap2component )
        install( PROGRAMS $<TARGET_FILE:kistudio_shim_window> DESTINATION cmd RENAME ${command}.exe )
    endforeach()
endif()
