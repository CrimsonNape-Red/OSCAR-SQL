#! /bin/bash
set -e
#
# Upgrade from a package whose removal script deletes /usr/share/<application> on upgrades too
# (2.2.0 and earlier, 2.2.1-beta-1). dpkg runs that old script after it has put the new files in
# place, so the translations and release notes would be lost. Make the old script do nothing
# unless the package is being removed; this must come before anything that can exit.
if [ "$1" = "upgrade" ]; then
    old_postrm=$(dpkg-query --control-path "$DPKG_MAINTSCRIPT_PACKAGE" postrm 2>/dev/null || true)
    if [ -f "$old_postrm" ] && ! grep -q 'remove|purge)' "$old_postrm"; then
        sed -i '1a case "$1" in remove|purge) ;; *) exit 0 ;; esac' "$old_postrm"
    fi
fi

#test USER (must be root) vs SUDO_USER (must be other than root but not empty)
if [ "$USER" != "root" ] || [ "$SUDO_USER" = "root" ] || [ -z "$SUDO_USER" ]; then
    echo "Installation must be done as normal user with sudo command. fatal error"
    exit
fi
#    do nothing

