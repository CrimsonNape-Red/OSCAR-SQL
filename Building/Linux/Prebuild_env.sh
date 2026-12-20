#!/bin/bash
# Installs what is needed to build OSCAR on Debian, Ubuntu and Linux Mint.
# OSCAR needs Qt 6; it does not build with Qt 5.
#
# sudo ./Prebuild_env.sh

apt update

# Ubuntu 22.04 has the Qt 6 serial port files under a different package name.
serialport=qt6-serialport-dev
if ! apt-cache show "$serialport" >/dev/null 2>&1; then
    serialport=libqt6serialport6-dev
fi

# qt6-connectivity-dev: Qt Bluetooth, for Bluetooth oximeter downloads in the Oximetry Wizard
# qt6-l10n-tools:       lrelease, which prepares the translations
# libqt6opengl6-dev:    Qt OpenGL; newer releases include it in qt6-base-dev and accept this name too
# qmake stops if any of these is missing.
apt install -y build-essential git qtcreator \
    qt6-base-dev libqt6opengl6-dev "$serialport" qt6-connectivity-dev qt6-l10n-tools \
    libqt6sql6-sqlite libgl1-mesa-dev libglu1-mesa-dev zlib1g-dev
