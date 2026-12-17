#!/usr/bin/env bash
# Makes the Debian package of an installed KiStudio.
#
#   build-deb.sh [--prefix /opt/kistudio] [--tree DIRECTORY] [--output DIRECTORY] [--revision N]
#
#   --prefix   where KiStudio is installed by the package (what it was built for)
#   --tree     where its files are now, when that is another place: the prefix inside a
#              staging folder ("DESTDIR=/tmp/stage cmake --install build" gives
#              /tmp/stage/opt/kistudio).  Default: the prefix itself.
#
# The package holds the installed tree as it is, under the same prefix, plus the
# "kistudio" command, the menu entry and the icons.  Its dependencies are worked out from
# the programs themselves (dpkg-shlibdeps), so they are right for the Ubuntu or Debian
# release this is run on, and the package is for that release.
#
# Needs: dpkg-dev (dpkg-deb, dpkg-shlibdeps).  No root rights.
#
# Environment:
#   KISTUDIO_MAINTAINER   "Name <address>" for the package's Maintainer field
set -euo pipefail

prefix=/opt/kistudio
tree=
output=$PWD
revision=1

while [ $# -gt 0 ]; do
    case "$1" in
        --prefix)   prefix=$2;   shift 2 ;;
        --tree)     tree=$2;     shift 2 ;;
        --output)   output=$2;   shift 2 ;;
        --revision) revision=$2; shift 2 ;;
        -h|--help)  sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "Unknown option: $1 (see --help)" >&2; exit 2 ;;
    esac
done

here=$(cd "$(dirname "$0")" && pwd)

for tool in dpkg-deb dpkg-shlibdeps dpkg-architecture; do
    command -v "$tool" >/dev/null 2>&1 || { echo "$tool is missing: sudo apt install dpkg-dev" >&2; exit 1; }
done

tree=${tree:-$prefix}

[ -x "$tree/bin/kicad" ] && [ -x "$tree/bin/kistudio" ] \
    || { echo "No KiStudio is installed in $tree." >&2; exit 1; }

case "$prefix" in
    /opt/*) ;;
    *) echo "The package is made for a prefix under /opt (this one: $prefix)." >&2; exit 1 ;;
esac

# --- versions ----------------------------------------------------------------------------
. /etc/os-release
kistudio_version=$(head -n 1 "$tree/share/kistudio/VERSION.txt" | tr -d '[:space:]')
[ -n "$kistudio_version" ] || { echo "no share/kistudio/VERSION.txt in $tree" >&2; exit 1; }
kicad_version=$(LD_LIBRARY_PATH="$tree/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" "$tree/bin/kicad-cli" version)
architecture=$(dpkg-architecture -qDEB_HOST_ARCH)
version="${kistudio_version}+kicad${kicad_version}-${revision}~${ID}${VERSION_ID}"
maintainer=${KISTUDIO_MAINTAINER:-KiStudio (unofficial KiCad build) <noreply@kistudio.invalid>}
package_file="kistudio_${version}_${architecture}.deb"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
root=$work/root

# --- the files ---------------------------------------------------------------------------
mkdir -p "$root$(dirname "$prefix")" "$root/DEBIAN"
cp -a "$tree" "$root$prefix"

# The command, the menu entry and the icons, where the desktop looks for them.
mkdir -p "$root/usr/bin" "$root/usr/share/applications"
ln -s "$prefix/bin/kistudio" "$root/usr/bin/kistudio"
install -m 644 "$tree/share/kistudio/kistudio.desktop" "$root/usr/share/applications/kistudio.desktop"

for icon in "$tree"/share/kistudio/kistudio_*.png; do
    size=$(basename "$icon" .png)
    size=${size#kistudio_}
    install -D -m 644 "$icon" "$root/usr/share/icons/hicolor/${size}x${size}/apps/kistudio.png"
done

# Python's caches belong to the Python of the machine the package is installed on; they
# are made there (postinst).
find "$root$prefix" -depth -type d -name __pycache__ -exec rm -rf {} +

# Links inside the tree, by the shortest relative way (the build writes one that climbs
# above the root directory).
while IFS= read -r link; do
    # Where the link is and where it leads once installed, with the package's root as /.
    directory=$(dirname "${link#"$root"}")
    target=$(cd / && realpath -m -s "$directory/$(readlink "$link")")

    case "$(readlink "$link")" in
        /*) target=$(realpath -m -s "$(readlink "$link")") ;;
    esac

    case "$target" in
        "$prefix"/*)
            [ -e "$root$target" ] || { echo "Link to nothing: ${link#"$root"} -> $target" >&2; exit 1; }
            ln -sfn "$(realpath -m -s --relative-to="$directory" "$target")" "$link"
            ;;
    esac
done < <(find "$root$prefix" -type l)

# Licence and changelog.
doc=$root/usr/share/doc/kistudio
mkdir -p "$doc"
sed "s/@KICAD_VERSION@/$kicad_version/g" "$here/copyright.in" > "$doc/copyright"
cat > "$work/changelog" <<CHANGELOG
kistudio ($version) ${VERSION_CODENAME:-unstable}; urgency=medium

  * KiStudio $kistudio_version on KiCad $kicad_version, built on ${PRETTY_NAME:-$ID $VERSION_ID}.

 -- $maintainer  $(date -R)
CHANGELOG
gzip -9 -n -c "$work/changelog" > "$doc/changelog.Debian.gz"

# Everything belongs to root in the package; make the modes plain as well.
chmod -R u+rwX,go+rX,go-w "$root"

# --- dependencies ------------------------------------------------------------------------
# The shared libraries the programs are linked against, with the versions this release
# has.  The package's own libraries (under the prefix) are found in the package itself.
mkdir -p "$work/debian"
printf 'Source: kistudio\n\nPackage: kistudio\nArchitecture: %s\n' "$architecture" > "$work/debian/control"

mapfile -t binaries < <(find "$root$prefix" -type f \( -name '*.so*' -o -name '*.kiface' -o -perm -u+x \) \
                             -exec sh -c 'head -c 4 "$1" | grep -q ELF' _ {} \; -print | sort)

shlibs=$(cd "$work" && dpkg-shlibdeps -O -S"$root" -l"$root$prefix/lib" --ignore-missing-info \
                                      -xkistudio "${binaries[@]}" 2>"$work/shlibdeps.log" \
         | sed -n 's/^shlibs:Depends=//p')

[ -n "$shlibs" ] || { cat "$work/shlibdeps.log" >&2; echo "dpkg-shlibdeps found no dependencies." >&2; exit 1; }

# What the programs load or start at run time without being linked against it: the
# OpenGL drivers, the circuit simulator, Python for scripting and plugins, the icon theme
# and the loader of its SVG icons, a font, and xdg-open.
python_series=$(python3 -c 'import sys; print("%d.%d" % sys.version_info[:2])')
python_next=$(python3 -c 'import sys; print("%d.%d" % (sys.version_info[0], sys.version_info[1] + 1))')
runtime="libgl1, libegl1, libgl1-mesa-dri, libngspice0, python3 (>= $python_series~), python3 (<< $python_next), python3-wxgtk4.0, adwaita-icon-theme, librsvg2-common, fonts-dejavu-core, xdg-utils"

# Present on this system under a name that carries the library version.
for pattern in 'libocct-visualization-*'; do
    package=$(dpkg-query -W -f '${Package}\n' "$pattern" 2>/dev/null | grep -v -- '-dev$' | sort | tail -n 1 || true)
    [ -n "$package" ] && runtime="$runtime, $package"
done

installed_size=$(du -k -s --apparent-size "$root" | cut -f 1)

cat > "$root/DEBIAN/control" <<CONTROL
Package: kistudio
Version: $version
Architecture: $architecture
Maintainer: $maintainer
Installed-Size: $installed_size
Depends: $shlibs, $runtime
Recommends: kicad-symbols, kicad-footprints, kicad-templates, x11-utils, dbus-x11
Suggests: kicad-packages3d
Provides: kicad (= $kicad_version)
Section: electronics
Priority: optional
Description: KiCad $kicad_version with the KiStudio workspace
 KiStudio is KiCad with a single-window workspace: a ribbon, document tabs for
 the schematic, the board, the 3D view and KiCad's other tools, a Projects pane
 and docked property dialogs.  The programs are KiCad's own (kicad, kicad-cli,
 pcbnew ...) and read and write KiCad's files.
 .
 Everything is installed under $prefix, so the package can be installed
 next to the kicad package.  When no other KiCad is on the PATH, KiCad's
 command names are linked into /usr/local/bin, so that scripts and agents that
 look for KiCad find this one.
 .
 This is not a package of the KiCad project.
CONTROL

for script in preinst postinst postrm; do
    install -m 755 "$here/$script" "$root/DEBIAN/$script"
done

(cd "$root" && find . -type f ! -path './DEBIAN/*' -printf '%P\0' | sort -z | xargs -0 md5sum) > "$root/DEBIAN/md5sums"
chmod 644 "$root/DEBIAN/md5sums" "$root/DEBIAN/control"

# --- the package -------------------------------------------------------------------------
mkdir -p "$output"
dpkg-deb --root-owner-group -Zxz --build "$root" "$output/$package_file" >/dev/null

echo "$output/$package_file"
