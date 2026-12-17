#!/usr/bin/env bash
# Removes KiStudio: /opt/kistudio, its menu entry and icons, and the commands that point
# into it.  KiCad's libraries (apt packages), your settings (~/.config/kicad) and your
# projects are left alone.
set -euo pipefail

if [ "$(id -u)" = 0 ]; then sudo=; else sudo=sudo; fi

# Installed from the Debian package: apt removes it, and what belongs to it.
if dpkg-query -W -f '${Status}' kistudio 2>/dev/null | grep -q 'ok installed'; then
    $sudo apt-get remove -y kistudio
    echo "KiStudio has been removed."
    exit 0
fi

for program in kistudio kicad kicad-cli eeschema pcbnew gerbview pl_editor pcb_calculator bitmap2component; do
    link=/usr/local/bin/$program

    # Only links that lead into KiStudio; another KiCad's commands are not ours to remove.
    if [ -L "$link" ] && [ "$(readlink "$link")" = "/opt/kistudio/bin/$program" ]; then
        $sudo rm -f "$link"
    fi
done

$sudo find /usr/local/lib -name kistudio-kicad.pth -delete 2>/dev/null || true
$sudo rm -f /usr/share/applications/kistudio.desktop

for size in 48 64 128 256; do
    $sudo rm -f "/usr/share/icons/hicolor/${size}x${size}/apps/kistudio.png"
done

$sudo rm -rf /opt/kistudio
command -v update-desktop-database >/dev/null 2>&1 && $sudo update-desktop-database -q /usr/share/applications || true

echo "KiStudio has been removed."
