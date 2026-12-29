# Homebrew packages of the program: pre2_definitive.nro (Nintendo Switch, devkitPro) and
# pre2_definitive.vpk (PlayStation Vita, VitaSDK). Included by src/shell/CMakeLists.txt. The
# toolchain files are those of the kits (NINTENDO_SWITCH, VITA); .github/workflows/platforms.yml
# has the whole recipe, docs/PLATFORMS.md what was tried.

set(PRE2_CONSOLE_ART "${PROJECT_SOURCE_DIR}/packaging")
set(_out "${CMAKE_BINARY_DIR}/pre2_definitive")

if(NINTENDO_SWITCH)
    set(_kit "$ENV{DEVKITPRO}")
    add_custom_command(TARGET pre2 POST_BUILD
        COMMAND "${_kit}/tools/bin/nacptool" --create "Prehistorik 2 Definitive" "missingno7" "${PROJECT_VERSION}" "${_out}.nacp"
        COMMAND "${_kit}/tools/bin/elf2nro" $<TARGET_FILE:pre2> "${_out}.nro" "--icon=${PRE2_CONSOLE_ART}/switch.jpg" "--nacp=${_out}.nacp"
        COMMENT "pre2_definitive.nro"
        VERBATIM)
elseif(VITA)
    # The version of a package has the form 00.12 (for 0.1.2).
    math(EXPR _vita_minor "${PROJECT_VERSION_MINOR} * 10 + ${PROJECT_VERSION_PATCH}")
    if(_vita_minor LESS 10)
        set(_vita_minor "0${_vita_minor}")
    endif()
    set(_kit "$ENV{VITASDK}")
    target_link_libraries(pre2 PRIVATE ScePower_stub)
    add_custom_command(TARGET pre2 POST_BUILD
        COMMAND "${_kit}/bin/arm-vita-eabi-strip" -g -o pre2_definitive.elf $<TARGET_FILE:pre2>
        COMMAND "${_kit}/bin/vita-elf-create" -s pre2_definitive.elf pre2_definitive.velf
        COMMAND "${_kit}/bin/vita-make-fself" -c -s pre2_definitive.velf eboot.bin
        COMMAND "${_kit}/bin/vita-mksfoex" -s "APP_VER=0${PROJECT_VERSION_MAJOR}.${_vita_minor}" -s TITLE_ID=PRDF00001 "Prehistorik 2 Definitive" param.sfo
        COMMAND "${_kit}/bin/vita-pack-vpk" -s param.sfo -b eboot.bin -a "${PRE2_CONSOLE_ART}/vita.png=sce_sys/icon0.png" pre2_definitive.vpk
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
        COMMENT "pre2_definitive.vpk"
        VERBATIM)
endif()
