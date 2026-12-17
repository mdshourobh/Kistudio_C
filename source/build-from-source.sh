#!/usr/bin/env bash
# Builds KiStudio from source: KiCad 10.0.8 with the KiStudio patch, installed to
# /opt/kistudio.  Written for Ubuntu 26.04; on another distribution install KiCad's build
# dependencies your own way and run it with --no-deps.
#
#   ./build-from-source.sh [--no-deps] [--jobs N] [--work DIR]
#
#   --no-deps    do not install build dependencies with apt
#   --jobs N     parallel compile jobs (default: number of processors)
#   --work DIR   where to download and build (default: ~/kistudio-build)
#
# Needs about 10 GB of disk space and, on an 8-core PC, about an hour.
set -euo pipefail

kicad_version=10.0.8
install_deps=yes
jobs=$(nproc)
work=$HOME/kistudio-build

while [ $# -gt 0 ]; do
    case "$1" in
        --no-deps) install_deps=no ;;
        --jobs)    jobs=$2; shift ;;
        --work)    work=$2; shift ;;
        -h|--help) sed -n '2,13p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "Unknown option: $1" >&2; exit 2 ;;
    esac
    shift
done

here=$(cd "$(dirname "$0")" && pwd)
patch=$here/kistudio-kicad-$kicad_version.patch
[ -f "$patch" ] || { echo "Missing $patch" >&2; exit 1; }

if [ "$(id -u)" = 0 ]; then sudo=; else sudo=sudo; fi

if [ "$install_deps" = yes ]; then
    echo "== Build tools and KiCad's build dependencies"
    export DEBIAN_FRONTEND=noninteractive
    $sudo apt-get update -qq
    $sudo apt-get install -y git build-essential cmake ninja-build \
                             pkg-config ca-certificates curl
    # The KiCad project's package archive for KiCad 10 (ppa:kicad/kicad-10.0-releases)
    # carries the source package whose build dependencies are wanted, and the symbol,
    # footprint and template libraries.  It is entered directly, with its signing key.
    . /etc/os-release
    $sudo tee /etc/apt/sources.list.d/kicad-10.0-releases.sources >/dev/null <<KICAD_ARCHIVE
Types: deb deb-src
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
    $sudo apt-get update -qq
    $sudo apt-get build-dep -y kicad
    $sudo apt-get install -y --no-install-recommends kicad-symbols kicad-footprints kicad-templates
fi

mkdir -p "$work"
cd "$work"

if [ ! -d "kicad-$kicad_version" ]; then
    echo "== KiCad $kicad_version sources"
    curl -L --fail -o "kicad-$kicad_version.tar.gz" \
         "https://gitlab.com/kicad/code/kicad/-/archive/$kicad_version/kicad-$kicad_version.tar.gz"
    tar -xzf "kicad-$kicad_version.tar.gz"

    echo "== KiStudio patch"
    # "git apply" works on a plain folder too, and knows the patch's binary files (icons).
    ( cd "kicad-$kicad_version" && git apply --whitespace=nowarn "$patch" )
    chmod +x "kicad-$kicad_version/kistudio/scripts/kistudio"
fi

# KiStudio's version is written once, in kistudio/VERSION.txt.
kistudio_version=$(head -n 1 "kicad-$kicad_version/kistudio/VERSION.txt" | tr -d '[:space:]')
echo "== Configure (KiStudio $kistudio_version)"
cmake -G Ninja -S "kicad-$kicad_version" -B build \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/opt/kistudio \
    -DDEFAULT_INSTALL_PATH=/opt/kistudio \
    -DKICAD_DATA=/opt/kistudio/share/kicad \
    -DKICAD_DOCS=/opt/kistudio/share/doc/kicad \
    -DKICAD_LIBRARY_DATA=/usr/share/kicad \
    -DCMAKE_INSTALL_RPATH=/opt/kistudio/lib \
    -DKICAD_VERSION_EXTRA="kistudio-$kistudio_version" \
    -DKICAD_BUILD_QA_TESTS=OFF \
    -DKICAD_BUILD_I18N=OFF \
    -DKICAD_INSTALL_DEMOS=OFF \
    -DKISTUDIO_UI=ON

echo "== Build ($jobs jobs)"
ninja -C build -j "$jobs"

echo "== Install to /opt/kistudio"
$sudo rm -rf /opt/kistudio
$sudo cmake --install build
$sudo ln -sfn /opt/kistudio/bin/kistudio /usr/local/bin/kistudio

echo
echo "Built and installed: $(/opt/kistudio/bin/kistudio --version)"
echo "Start it with:  kistudio"
echo "For the menu entry and KiCad's command names, see linux/install-kistudio.sh"
echo "(its last two sections), or make a package of /opt/kistudio:"
echo "    tar -C /opt -cJf kistudio-$kistudio_version-kicad$kicad_version-\$(. /etc/os-release; echo \$ID\$VERSION_ID)-amd64.tar.xz kistudio"
