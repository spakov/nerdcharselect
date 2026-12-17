cmake_minimum_required (VERSION 3.16 FATAL_ERROR)

project(nerdcharselect VERSION 1.0.0)

set (QT_MIN_VERSION "6.7.0")
set (KF_MIN_VERSION "6.6.0")

find_package (ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

include(ECMAddAppIcon)
include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(ECMSetupVersion)
include(KDEClangFormat)
include(ECMDeprecationSettings)
include(ECMQtDeclareLoggingCategory)
include(ECMAddTests)

find_package (Qt6 ${QT_MIN_VERSION} CONFIG REQUIRED COMPONENTS
    Core
    Widgets
)

if(BUILD_TESTING)
    find_package(Qt6 ${QT_MIN_VERSION} CONFIG REQUIRED COMPONENTS Test)
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)

# Font formats, color fonts and per-character coverage for the Fonts tab. Optional:
# without it, the Fonts tab shows what Qt knows (families, styles, monospace).
include(FeatureSummary)
find_package(Fontconfig)
set_package_properties(Fontconfig PROPERTIES TYPE RECOMMENDED PURPOSE "Font details and character coverage in the Fonts tab")

find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS
    CoreAddons
    Crash
    I18n
    WidgetsAddons
    XmlGui
    ConfigWidgets
    IconThemes
)

ecm_setup_version(${PROJECT_VERSION} VARIABLE_PREFIX NERDCHARSELECT VERSION_HEADER nerdcharselect_version.h)

if(ECM_VERSION VERSION_GREATER_EQUAL "6.33.0")
    add_definitions(-DQT_LEAN_HEADERS=2)
endif()
ecm_set_disabled_deprecation_versions(QT 6.10.0 KF 6.18.0)

# Nerd Fonts glyph names (see nerdfonts/README.md), compiled into the widget library
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/nerdfontsdata_generated.inc
    COMMAND Python3::Interpreter -I
        ${CMAKE_CURRENT_SOURCE_DIR}/nerdfonts/generate-nerdfonts-data.py
        ${CMAKE_CURRENT_SOURCE_DIR}/nerdfonts/glyphnames.json
        ${CMAKE_CURRENT_SOURCE_DIR}/nerdfonts/i_material.sh
        ${CMAKE_CURRENT_SOURCE_DIR}/nerdfonts/history.tsv
        ${CMAKE_CURRENT_BINARY_DIR}/nerdfontsdata_generated.inc
    DEPENDS
        nerdfonts/generate-nerdfonts-data.py
        nerdfonts/glyphnames.json
        nerdfonts/i_material.sh
        nerdfonts/history.tsv
    COMMENT "Generating Nerd Fonts glyph data"
    VERBATIM
)

# Unicode ages, emoji and CLDR keywords (see unicode/README.md), compiled into the widget library
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/unicodedata_generated.inc
    COMMAND Python3::Interpreter -I
        ${CMAKE_CURRENT_SOURCE_DIR}/unicode/generate-unicode-data.py
        ${CMAKE_CURRENT_SOURCE_DIR}/unicode/DerivedAge.txt
        ${CMAKE_CURRENT_SOURCE_DIR}/unicode/emoji-test.txt
        ${CMAKE_CURRENT_SOURCE_DIR}/unicode/cldr-version.txt
        ${CMAKE_CURRENT_SOURCE_DIR}/unicode/cldr-annotations-en.xml
        ${CMAKE_CURRENT_SOURCE_DIR}/unicode/cldr-annotationsDerived-en.xml
        ${CMAKE_CURRENT_BINARY_DIR}/unicodedata_generated.inc
    DEPENDS
        unicode/generate-unicode-data.py
        unicode/DerivedAge.txt
        unicode/emoji-test.txt
        unicode/cldr-version.txt
        unicode/cldr-annotations-en.xml
        unicode/cldr-annotationsDerived-en.xml
    COMMENT "Generating Unicode and emoji data"
    VERBATIM
)

# Vendored KCharSelect widget (from KWidgetsAddons, see charselect/UPSTREAM.md)
add_library(charselect STATIC
    charselect/nerdfontsdata.cpp
    charselect/nerdfontsdata_p.h
    charselect/charescapes.cpp
    charselect/charescapes.h
    charselect/emojidata.cpp
    charselect/emojidata_p.h
    charselect/favorites.cpp
    charselect/favorites_p.h
    charselect/fontcatalog.cpp
    charselect/fontcatalog_p.h
    ${CMAKE_CURRENT_BINARY_DIR}/nerdfontsdata_generated.inc
    ${CMAKE_CURRENT_BINARY_DIR}/unicodedata_generated.inc
    charselect/kcharselect.cpp
    charselect/kcharselect.h
    charselect/kcharselect_p.h
    charselect/kcharselectdata.cpp
    charselect/kcharselectdata_p.h
)
ecm_qt_declare_logging_category(charselect
    HEADER loggingcategory.h
    IDENTIFIER NerdCharSelectWidgetLog
    CATEGORY_NAME nerdcharselect.widget
    DEFAULT_SEVERITY Warning
)
qt_add_resources(charselect "charselect-data"
    PREFIX "/nerdcharselect"
    BASE charselect
    FILES charselect/kcharselect-data
)
# NerdCharSelect: Nerd Fonts' descriptions of the fonts it patches
qt_add_resources(charselect "nerdfonts-fonts"
    PREFIX "/nerdcharselect"
    BASE nerdfonts
    FILES nerdfonts/fonts.json
)
target_include_directories(charselect PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/charselect)
target_link_libraries(charselect PUBLIC Qt6::Widgets)
if(Fontconfig_FOUND)
    target_link_libraries(charselect PRIVATE Fontconfig::Fontconfig)
    target_compile_definitions(charselect PRIVATE HAVE_FONTCONFIG=1)
else()
    target_compile_definitions(charselect PRIVATE HAVE_FONTCONFIG=0)
endif()

add_executable(nerdcharselect)

ecm_add_app_icon(nerdcharselect
    ICONS
        pics/16-apps-nerdcharselect.png
        pics/22-apps-nerdcharselect.png
        pics/32-apps-nerdcharselect.png
        pics/48-apps-nerdcharselect.png
        pics/64-apps-nerdcharselect.png
        pics/128-apps-nerdcharselect.png
        pics/256-apps-nerdcharselect.png
        pics/512-apps-nerdcharselect.png
        pics/1024-apps-nerdcharselect.png
)

target_sources(nerdcharselect PRIVATE
    kcharselectdia.cc
    kcharselectdia.h
    main.cc

    nerdcharselect.qrc
)

target_link_libraries(nerdcharselect
    charselect
    KF6::CoreAddons
    KF6::Crash
    KF6::I18n
    KF6::WidgetsAddons
    KF6::XmlGui
    KF6::ConfigWidgets
    KF6::IconThemes
)

install(TARGETS nerdcharselect ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})

install(FILES com.spakov.NerdCharSelect.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES com.spakov.NerdCharSelect.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR})

# App icon (see pics/README.md)
install(FILES pics/nerdcharselect.svg
    DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps RENAME com.spakov.NerdCharSelect.svg)
foreach(size 16 22)
    install(FILES pics/${size}-apps-nerdcharselect.png
        DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/${size}x${size}/apps RENAME com.spakov.NerdCharSelect.png)
endforeach()

if(BUILD_TESTING)
    ecm_add_test(autotests/kcharselect_unittest.cpp
        TEST_NAME kcharselect_unittest
        LINK_LIBRARIES charselect Qt6::Test
    )
    ecm_add_test(autotests/nerdfontsdata_test.cpp
        TEST_NAME nerdfontsdata_test
        LINK_LIBRARIES charselect Qt6::Test
    )
    ecm_add_test(autotests/emojidata_test.cpp
        TEST_NAME emojidata_test
        LINK_LIBRARIES charselect Qt6::Test
    )
    ecm_add_test(autotests/fontcatalog_test.cpp
        TEST_NAME fontcatalog_test
        LINK_LIBRARIES charselect Qt6::Test
    )
    ecm_add_test(autotests/favorites_test.cpp
        TEST_NAME favorites_test
        LINK_LIBRARIES charselect Qt6::Test
    )
    ecm_add_test(autotests/charescapes_test.cpp
        TEST_NAME charescapes_test
        LINK_LIBRARIES charselect Qt6::Test
    )
endif()

feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)

file(GLOB ALL_CLANG_FORMAT_SOURCE_FILES *.cc *.h)
kde_clang_format(${ALL_CLANG_FORMAT_SOURCE_FILES})
