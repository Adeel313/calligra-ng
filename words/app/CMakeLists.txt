project(wordsapp)

include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/../part
    ${CMAKE_CURRENT_BINARY_DIR}/../part
)

set(words_KDEINIT_SRCS main.cpp )

if(NOT WIN32)
    file(GLOB ICONS_SRCS "${CMAKE_CURRENT_SOURCE_DIR}/../pics/*-apps-calligrawords.png")
    ecm_add_app_icon(kdeinit_app_ICONS_SRCS ICONS ${ICONS_SRCS})
endif()

add_executable( calligrawords ${words_KDEINIT_SRCS})
calligra_add_windows_icon(calligrawords)

if (APPLE)
   set_target_properties(calligrawords PROPERTIES MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.template)
   set_target_properties(calligrawords PROPERTIES MACOSX_BUNDLE_GUI_IDENTIFIER "org.kde.calligrawords")
   set_target_properties(calligrawords PROPERTIES MACOSX_BUNDLE_BUNDLE_NAME "Words")
   install( FILES ${CMAKE_CURRENT_BINARY_DIR}/words_KDEINIT_SRCS.icns DESTINATION ${KDE_INSTALL_BUNDLEDIR}/calligrawords.app/Contents/Resources)
endif ()

target_link_libraries(calligrawords   komain )
target_link_libraries(calligrawords KF6::ColorScheme Qt6::QuickControls2)

qt_add_resources(calligrawords words_color_schemes
    PREFIX "/org.kde.kcolorscheme/color-schemes"
    BASE "color-schemes"
    FILES
        color-schemes/BreezeLight.colors
        color-schemes/BreezeDark.colors
        color-schemes/BreezeClassic.colors
        color-schemes/Oxygen.colors
        color-schemes/OxygenCold.colors
        color-schemes/OxygenDark.colors
)

if(WIN32)
    find_package(KF6BreezeIcons ${REQUIRED_KF6_VERSION} REQUIRED)
    target_link_libraries(calligrawords KF6::BreezeIcons)
    set(CALLIGRA_WORDS_OXYGEN_ICON_DIR "" CACHE PATH "Path to the installed Oxygen icon theme directory")
    if(CALLIGRA_WORDS_OXYGEN_ICON_DIR)
        if(NOT EXISTS "${CALLIGRA_WORDS_OXYGEN_ICON_DIR}/index.theme")
            message(FATAL_ERROR "The Oxygen icon theme directory needs an index.theme file")
        endif()
        install(DIRECTORY "${CALLIGRA_WORDS_OXYGEN_ICON_DIR}/"
            DESTINATION "${KDE_INSTALL_BINDIR}/icons/oxygen" COMPONENT words-oxygen-icons)
    endif()
    set(CALLIGRA_WORDS_EXTRA_ICON_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/icons/WhiteSur" CACHE STRING "Additional installed icon theme directories for Words")
    list(APPEND CALLIGRA_WORDS_EXTRA_ICON_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/icons/WhiteSur")
    list(REMOVE_DUPLICATES CALLIGRA_WORDS_EXTRA_ICON_DIRS)
    foreach(theme_dir IN LISTS CALLIGRA_WORDS_EXTRA_ICON_DIRS)
        if(NOT EXISTS "${theme_dir}/index.theme")
            message(FATAL_ERROR "Missing index.theme in ${theme_dir}")
        endif()
        get_filename_component(theme_name "${theme_dir}" NAME)
        install(DIRECTORY "${theme_dir}/"
            DESTINATION "${KDE_INSTALL_BINDIR}/icons/${theme_name}" COMPONENT words-extra-icons)
    endforeach()
endif()

install(TARGETS calligrawords  ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})

install(TARGETS calligrawords  ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})

install(PROGRAMS org.kde.calligra.words.desktop  DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES org.kde.calligra.words.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR})
install(FILES org.kde.calligra.words.svg DESTINATION ${KDE_INSTALL_FULL_ICONDIR}/hicolor/scalable/apps)
