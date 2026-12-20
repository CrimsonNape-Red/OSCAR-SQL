OSCAR 2 needs Qt 6. It does not build with Qt 5.

On Debian, Ubuntu and Linux Mint, install everything needed with `sudo ./Prebuild_env.sh`, or by hand:

    $ sudo apt install build-essential git qt6-base-dev libqt6opengl6-dev qt6-serialport-dev qt6-connectivity-dev qt6-l10n-tools libqt6sql6-sqlite libgl1-mesa-dev libglu1-mesa-dev zlib1g-dev

On Ubuntu 22.04, use `libqt6serialport6-dev` in place of `qt6-serialport-dev`. The script also installs
Qt Creator (package qtcreator), which is optional.

If qmake stops with `lrelease: not found`, qt6-l10n-tools is missing. If it stops with
`Unknown module(s) in QT: opengl`, libqt6opengl6-dev is missing.

The Oximetry Wizard's Bluetooth downloads need the Qt Bluetooth module
(package qt6-connectivity-dev) and Qt D-Bus (part of qt6-base-dev). qmake stops if either
is missing; add `CONFIG+=no_bluetooth` to build without Bluetooth on purpose (the
Viatom/Wellue USB cables and data files still work). At run time Bluetooth needs
libqt6bluetooth6 and the BlueZ Bluetooth service (package bluez, `systemctl status bluetooth`).
The current pre-built downloads use the distribution-supplied version of Qt.

Shadow building is recommneded to avoid cluttering up the git source code folder.

The following does not use the QT creator package, and assumes the directory structure shown.
After installing the required packages:

    $ mkdir OSCAR
    $ cd OSCAR
    $ git clone https://gitlab.com/CrimsonNape/OSCAR-SQL.git OSCAR-code
    $ mkdir build
    $ cd build
    $ qmake6 ../OSCAR-code/OSCAR_QT.pro
    $ make

After successful compilation, you can execute in place with ./oscar/OSCAR,
or build an installable package with one of the mkXXXX.sh scripts. It is recommended to create a
Packages folder within OSCAR and copy the scripts and associated files to it to avoid cluttering up the git source tree.
