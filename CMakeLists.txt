# Plasma's Global Menu widget (plasma-workspace 6.8.4, applets/appmenu) built on its own, with a
# menu for when no window is active. See README.md.
cmake_minimum_required(VERSION 3.22)
project(fexplorer-globalmenu)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(QT_MIN_VERSION 6.8)

find_package(ECM 6.0 REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(ECMQtDeclareLoggingCategory)

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Core DBus Gui Qml Quick Widgets)
find_package(KF6 REQUIRED COMPONENTS Config CoreAddons I18n Package WindowSystem)
find_package(Plasma REQUIRED)
find_package(LibTaskManager REQUIRED)

if(NOT COMMAND plasma_add_applet)
    message(FATAL_ERROR "This Plasma has no plasma_add_applet; Plasma 6.6 or later is needed")
endif()

# the translations of the original widget
add_definitions(-DTRANSLATION_DOMAIN=\"plasma_applet_org.kde.plasma.appmenu\")

add_subdirectory(libdbusmenuqt)

# the strings of the application menu (catalog "wappmenu", see appmenumodel.cpp)
ki18n_install(po)

plasma_add_applet(io.github.xhkzeroone.globalmenu
    QML_SOURCES
        qml/configGeneral.qml
        qml/config.qml
        qml/main.qml
        qml/MenuDelegate.qml
    CPP_SOURCES
        appmenuapplet.cpp
        appmenumodel.cpp
    RESOURCES
        main.xml
    QML_ARGS DEPENDENCIES QtCore org.kde.plasma.core
)

target_link_libraries(io.github.xhkzeroone.globalmenu PRIVATE
    Qt::Core
    Qt::Widgets
    Qt::Quick
    Qt::DBus
    Plasma::Plasma
    KF6::WindowSystem
    KF6::ConfigCore
    KF6::I18n
    PW::LibTaskManager
    dbusmenuqt
)
