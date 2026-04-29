QT       += core gui widgets serialport

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

CONFIG += c++17

TARGET = SerialMonitor
TEMPLATE = app

HEADERS += \
    commandmanager.h \
    compat.h \
    csvlogger.h \
    datacompare.h \
    mainwindow.h \
    rxcompareengine.h \
    rxdataparser.h \
    serialhandler.h \
    simulator.h \ \
    toggleswitch.h

SOURCES += \
    commandmanager.cpp \
    csvlogger.cpp \
    datacompare.cpp \
    main.cpp \
    mainwindow.cpp \
    rxcompareengine.cpp \
    rxdataparser.cpp \
    serialhandler.cpp \
    simulator.cpp \

RESOURCES += \
    resources.qrc

DISTFILES += \
    style.qss
