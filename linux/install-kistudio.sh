#!/usr/bin/env bash
# Installs KiStudio on Ubuntu 26.04 (a PC running Ubuntu, or Ubuntu 26.04 inside WSL 2).
#
#   ./install-kistudio.sh [options]
#
#   --with-3d-models        also install KiCad's 3D model library (several GB)
#   --no-libraries          do not install KiCad's symbol, footprint and template libraries
#   --kicad-commands=MODE   auto (default), yes or no: put kicad, kicad-cli, pcbnew ... on
#                           the PATH as well, so that scripts and agents that look for
#                           KiCad find this one.  "auto" does it unless another KiCad is
#                           already on the PATH.
#   --desktop-entry=MODE    auto (default), yes or no: add KiStudio to the desktop's
#                           application menu.  "auto" does it on a Linux desktop and not
#                           under WSL, where the Windows installer makes the shortcut.
#   --force                 install on a system other than Ubuntu 26.04 x86-64 anyway
#
# What it does: installs the packages KiStudio needs with apt, unpacks KiStudio to
# /opt/kistudio, and adds the "kistudio" command.  It asks for your password (sudo).
# Your KiCad settings and projects are not touched.  Remove with uninstall-kistudio.sh.
set -euo pipefail

with_3d_models=no
libraries=yes
kicad_commands=auto
desktop_entry=auto
force=no

for argument in "$@"; do
    case "$argument" in
        --with-3d-models)    with_3d_models=yes ;;
        --no-libraries)      libraries=no ;;
        --kicad-commands=*)  kicad_commands=${argument#*=} ;;
        --desktop-entry=*)   desktop_entry=${argument#*=} ;;
        --force)             force=yes ;;
        -h|--help)           sed -n '2,22p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "Unknown option: $argument (see --help)" >&2; exit 2 ;;
    esac
done

here=$(cd "$(dirname "$0")" && pwd)
package=$(ls "$here"/kistudio-*.tar.xz 2>/dev/null | sort | tail -n 1 || true)

if [ -z "$package" ]; then
    echo "The KiStudio package (kistudio-*.tar.xz) is not next to this script." >&2
    exit 1
fi

# A KiStudio installed from the Debian package belongs to apt; this installer would put
# files under it that apt does not know.
if dpkg-query -W -f '${Status}' kistudio 2>/dev/null | grep -q 'ok installed'; then
    echo "KiStudio is installed from its Debian package ($(dpkg-query -W -f '${Version}' kistudio))."
    echo "Update it with:  sudo apt install ./kistudio_*.deb"
    echo "or remove it first (sudo apt remove kistudio) to use this installer instead."
    exit 1
fi

# --- what this package was built for ----------------------------------------------------
. /etc/os-release
machine=$(uname -m)

if [ "${ID:-}" != ubuntu ] || [ "${VERSION_ID:-}" != 26.04 ] || [ "$machine" != x86_64 ]; then
    echo "This package was built on Ubuntu 26.04 for x86-64 PCs."
    echo "This system is: ${PRETTY_NAME:-unknown} on $machine."

    if [ "$force" != yes ]; then
        echo "It is unlikely to run here.  Build from source instead (see source/), or"
        echo "pass --force to try anyway."
        exit 1
    fi
fi

if [ "$(id -u)" = 0 ]; then
    sudo=
else
    sudo=sudo
    echo "Installing KiStudio needs administrator rights; sudo may ask for your password."
fi

export DEBIAN_FRONTEND=noninteractive

# --- packages ----------------------------------------------------------------------------
# The libraries the programs are linked against, as Ubuntu 26.04 names them, and what the
# interface needs at run time (icon theme, SVG icons, OpenGL drivers, a font), and the
# tools to unpack the package.
packages="
    libc6 libstdc++6 libgcc-s1 zlib1g libzstd1
    libgtk-3-0t64 libglib2.0-0t64 libcairo2 libfontconfig1 libfreetype6 libharfbuzz0b
    libwxbase3.2-1t64 libwxgtk3.2-1t64 libwxgtk-gl3.2-1t64 libwxgtk-webview3.2-1t64
    libglu1-mesa libglx0 libgl1 libegl1 libopengl0 libgl1-mesa-dri
    libx11-6 libwayland-client0
    libocct-data-exchange-7.9 libocct-foundation-7.9 libocct-modeling-algorithms-7.9
    libocct-modeling-data-7.9 libocct-ocaf-7.9 libocct-visualization-7.9
    libcurl4t64 libgit2-1.9 libnng1 libprotobuf32t64 libodbc2 libpoppler-glib8t64
    libsecret-1-0 libspnav0 libngspice0
    libpython3.14 python3 python3-wxgtk4.0
    adwaita-icon-theme librsvg2-common fonts-dejavu-core xdg-utils dbus-x11 x11-utils
    xz-utils tar
"

echo "== Installing the packages KiStudio needs"
# An archive that cannot be reached (a network problem, an unrelated package source) is not
# a reason to stop: the packages are installed from the lists that are there.
$sudo apt-get update -qq || echo "Note: the package lists could not be refreshed completely; continuing."
# shellcheck disable=SC2086
$sudo apt-get install -y --no-install-recommends $packages

if [ "$libraries" = yes ]; then
    echo "== Installing KiCad's symbol, footprint and template libraries (KiCad 10 archive)"

    # The KiCad project's package archive for KiCad 10 (ppa:kicad/kicad-10.0-releases),
    # entered directly with its signing key, so that nothing has to be looked up online.
    if ! apt-cache policy kicad-symbols 2>/dev/null | grep -q 'kicad-10.0-releases'; then
        $sudo apt-get install -y --no-install-recommends ca-certificates
        $sudo tee /etc/apt/sources.list.d/kicad-10.0-releases.sources >/dev/null <<KICAD_ARCHIVE
Types: deb
URIs: https://ppa.launchpadcontent.net/kicad/kicad-10.0-releases/ubuntu/
Suites: ${VERSION_CODENAME:-resolute}
Components: main
Signed-By:
 -----BEGIN PGP PUBLIC KEY BLOCK-----
 .
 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
 =ueDN
 -----END PGP PUBLIC KEY BLOCK-----
KICAD_ARCHIVE
    fi

    library_packages="kicad-symbols kicad-footprints kicad-templates"

    if [ "$with_3d_models" = yes ]; then
        library_packages="$library_packages kicad-packages3d"
    fi

    # KiStudio works without them (with empty library lists); do not stop for a network
    # problem here.
    # shellcheck disable=SC2086
    if $sudo apt-get update -qq && $sudo apt-get install -y --no-install-recommends $library_packages; then
        libraries_installed=yes
    else
        libraries_installed=no
        echo "WARNING: KiCad's libraries could not be installed (network?).  KiStudio is"
        echo "installed all the same; run this installer again later to add them."
    fi
fi

# --- KiStudio itself ---------------------------------------------------------------------
echo "== Unpacking KiStudio to /opt/kistudio"

if pgrep -f '^/opt/kistudio/bin/' >/dev/null 2>&1 || pgrep -f '/opt/kistudio/bin/kicad' >/dev/null 2>&1; then
    echo "KiStudio is running.  Close it and run this installer again." >&2
    exit 1
fi

$sudo rm -rf /opt/kistudio
$sudo mkdir -p /opt
$sudo tar -xJf "$package" -C /opt
$sudo chown -R root:root /opt/kistudio
$sudo ln -sfn /opt/kistudio/bin/kistudio /usr/local/bin/kistudio

# --- the desktop's application menu ------------------------------------------------------
if [ "$desktop_entry" = auto ]; then
    if [ -n "${WSL_DISTRO_NAME:-}" ]; then desktop_entry=no; else desktop_entry=yes; fi
fi

if [ "$desktop_entry" = yes ]; then
    echo "== Adding KiStudio to the application menu"
    $sudo install -D -m 644 /opt/kistudio/share/kistudio/kistudio.desktop \
          /usr/share/applications/kistudio.desktop

    for size in 48 64 128 256; do
        $sudo install -D -m 644 "/opt/kistudio/share/kistudio/kistudio_$size.png" \
              "/usr/share/icons/hicolor/${size}x${size}/apps/kistudio.png"
    done

    command -v update-desktop-database >/dev/null 2>&1 \
        && $sudo update-desktop-database -q /usr/share/applications || true
    command -v gtk-update-icon-cache >/dev/null 2>&1 \
        && $sudo gtk-update-icon-cache -q -f /usr/share/icons/hicolor || true
fi

# --- KiCad's own command names -----------------------------------------------------------
kicad_programs="kicad kicad-cli eeschema pcbnew gerbview pl_editor pcb_calculator bitmap2component"

if [ "$kicad_commands" = auto ]; then
    kicad_commands=yes

    for program in kicad kicad-cli; do
        found=$(command -v "$program" 2>/dev/null || true)

        if [ -n "$found" ] && [ "$(readlink -f "$found")" != "/opt/kistudio/bin/$program" ]; then
            echo "Another KiCad is on the PATH ($found); its commands are left as they are."
            kicad_commands=no
            break
        fi
    done
fi

if [ "$kicad_commands" = yes ]; then
    echo "== Putting KiCad's commands on the PATH (kicad, kicad-cli, pcbnew ...)"

    for program in $kicad_programs; do
        [ -x "/opt/kistudio/bin/$program" ] && $sudo ln -sfn "/opt/kistudio/bin/$program" "/usr/local/bin/$program"
    done

    # "import pcbnew" for the system's Python, as a KiCad package provides it.
    site=$(python3 -c 'import sysconfig; print(sysconfig.get_path("purelib", "posix_local"))' 2>/dev/null \
           || echo /usr/local/lib/python3/dist-packages)
    $sudo mkdir -p "$site"
    echo /opt/kistudio/lib/python3/dist-packages | $sudo tee "$site/kistudio-kicad.pth" >/dev/null
fi

# --- done --------------------------------------------------------------------------------
echo
echo "Installed: $(/opt/kistudio/bin/kistudio --version)"
echo "Start it with the command:  kistudio"
[ "$desktop_entry" = yes ] && echo "or from the application menu: KiStudio"
[ "$kicad_commands" = yes ] && echo "KiCad's commands are on the PATH: $(/opt/kistudio/bin/kicad-cli version) (kicad-cli version)"
[ "${libraries_installed:-}" = no ] && echo "KiCad's libraries are NOT installed yet (see the warning above)."
exit 0
