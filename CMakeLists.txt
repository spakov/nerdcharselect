cmake_minimum_required (VERSION 3.16 FATAL_ERROR)

project(nerdcharselect VERSION 0.1.0)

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
include(KDEGitCommitHooks)
include(ECMDeprecationSettings)

find_package (Qt6 ${QT_MIN_VERSION} CONFIG REQUIRED COMPONENTS
    Core
    Widgets
)

find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS
    Bookmarks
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

add_executable(nerdcharselect)

ecm_add_app_icon(nerdcharselect
    ICONS
        pics/16-apps-kcharselect.png
        pics/32-apps-kcharselect.png
        pics/64-apps-kcharselect.png
        pics/128-apps-kcharselect.png
        pics/256-apps-kcharselect.png
        pics/512-apps-kcharselect.png
        pics/1024-apps-kcharselect.png
)

target_sources(nerdcharselect PRIVATE
    kcharselectdia.cc
    kcharselectdia.h
    main.cc

    nerdcharselect.qrc
)

target_link_libraries(nerdcharselect
    KF6::Bookmarks
    KF6::CoreAddons
    KF6::Crash
    KF6::I18n
    KF6::WidgetsAddons
    KF6::XmlGui
    KF6::ConfigWidgets
    KF6::IconThemes
    KF6::BookmarksWidgets
)

install(TARGETS nerdcharselect ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})

install(FILES com.spakov.NerdCharSelect.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES com.spakov.NerdCharSelect.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR})



feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)

file(GLOB_RECURSE ALL_CLANG_FORMAT_SOURCE_FILES *.cc *.h)
kde_clang_format(${ALL_CLANG_FORMAT_SOURCE_FILES})

kde_configure_git_pre_commit_hook(CHECKS CLANG_FORMAT)
