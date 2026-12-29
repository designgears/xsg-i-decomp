#!/bin/sh
# Package the PC port for macOS (arm64) as one app, signed ad hoc, and a disk image of it.  See port/docs/PACKAGING.md.
#
#   port/packaging/make_mac_app.sh GAME GPU_BUILD LICENSES [OUT]
#
#   GAME       the 64-bit game: x32/xsg linked on the Mac from the objects lowered for arm64-apple-macos (X32.md),
#              lowered from a build configured with -DXSG_PACKAGED=ON (no build machine's paths in it)
#   GPU_BUILD  the xsg-gpu build folder (MACOS.md): xsg-gpu with the Vulkan loader, both drivers and SDL3 next to it
#   LICENSES   the folder `licenses.sh OUT BUILD SDL_LICENSE mac` made on Linux
#   OUT        default: ./Xenosaga Episode I Redux.app; the disk image is OUT without .app, plus .dmg
#
# The game starts its renderer as <its folder>/gpu/xsg-gpu (here through a link named as the game): the app is Contents/MacOS/xsg and Contents/MacOS/gpu, a
# link to Contents/Resources/gpu, which holds the build folder's files as they are (the drivers' manifests point at
# ../../; codesign wants no such data files among the programs in Contents/MacOS).
# The binaries hold none of the game's bytes: the game reads them from the player's own disc image.
set -eu
[ $# -ge 3 ] || { sed -n '4,11p' "$0"; exit 2; }
game=$1 gpu=$2 lic=$3 out=${4:-"Xenosaga Episode I Redux.app"}
here=$(cd "$(dirname "$0")" && pwd)
for f in "$game" "$gpu/xsg-gpu"; do [ -x "$f" ] || { echo "missing $f" >&2; exit 1; }; done
for f in SOURCES.txt THIRD_PARTY.md KosmicKrisp.MIT.txt; do
    [ -f "$lic/$f" ] || { echo "$lic is not a mac licences folder (licenses.sh ... mac): no $f" >&2; exit 1; }
done
file "$game" | grep -q 'Mach-O 64-bit executable arm64' || { echo "$game is not an arm64 Mach-O program" >&2; exit 1; }

rm -rf "$out"
r="$out/Contents/Resources/gpu"
mkdir -p "$out/Contents/MacOS" "$r/vulkan"
cp "$game" "$out/Contents/MacOS/xsg"
ln -s ../Resources/gpu "$out/Contents/MacOS/gpu"
cp "$gpu/xsg-gpu" "$gpu"/*.dylib "$r/"
# the game starts the renderer by this link: the Dock and the menu bar name a program without a bundle of its own by
# the path it was started by ("xsg-gpu" otherwise)
ln -s xsg-gpu "$r/Xenosaga Episode I Redux"
cp -R "$gpu/vulkan/icd.d" "$r/vulkan/"
# runtime data (port/assets: input prompt icons, the upscaler's weights): xsg-gpu looks in <its folder>/../share/xsg
mkdir -p "$out/Contents/Resources/share/xsg"
cp -R "$here/../assets/." "$out/Contents/Resources/share/xsg/"
cp -R "$lic" "$out/Contents/Resources/licenses"
# the icon (xsg.svg, as the other packages): drawn by macOS itself at 824 of 1024 pixels with a clear margin, the
# size of the other apps' icons in the Dock
ic=$(mktemp -d)
sips -s format png -z 824 824 "$here/xsg.svg" --out "$ic/art.png" >/dev/null
sips -p 1024 1024 "$ic/art.png" --out "$ic/1024.png" >/dev/null
mkdir "$ic/xsg.iconset"
for n in 16 32 128 256 512; do
    sips -z $n $n "$ic/1024.png" --out "$ic/xsg.iconset/icon_${n}x${n}.png" >/dev/null
    sips -z $((n * 2)) $((n * 2)) "$ic/1024.png" --out "$ic/xsg.iconset/icon_${n}x${n}@2x.png" >/dev/null
done
iconutil -c icns "$ic/xsg.iconset" -o "$out/Contents/Resources/xsg.icns"
cp "$ic/1024.png" "$out/Contents/Resources/xsg.png"   # the Dock icon of xsg-gpu's window (mac.cpp ShowIcon)
rm -rf "$ic"
# SDL3 as a versioned framework again (the build's copy has its links resolved, which codesign refuses), no headers
fw="$r/SDL3.framework"
mkdir -p "$fw/Versions"
ditto "$gpu/SDL3.framework/Versions/A" "$fw/Versions/A"
rm -rf "$fw/Versions/A/Headers"
ln -s A "$fw/Versions/Current"
ln -s Versions/Current/SDL3 "$fw/SDL3"
ln -s Versions/Current/Resources "$fw/Resources"
# only the folder next to it: the build's search path into the SDK does not exist on the player's Mac
for p in $(otool -l "$r/xsg-gpu" | awk '/LC_RPATH/ {f=1} f && $1 == "path" {print $2; f=0}'); do
    [ "$p" = "@executable_path" ] || install_name_tool -delete_rpath "$p" "$r/xsg-gpu"
done
# no debug entries: the linker lists its object files by the build machine's folders (the symbols stay, for crash reports)
strip -S "$out/Contents/MacOS/xsg" "$r/xsg-gpu"

cat > "$out/Contents/Info.plist" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleExecutable</key><string>xsg</string>
	<key>CFBundleIconFile</key><string>xsg</string>
	<key>CFBundleIdentifier</key><string>org.xsgport.xsg</string>
	<key>CFBundleName</key><string>Xenosaga Episode I Redux</string>
	<key>CFBundleDisplayName</key><string>Xenosaga Episode I Redux</string>
	<key>CFBundlePackageType</key><string>APPL</string>
	<key>CFBundleShortVersionString</key><string>1.0</string>
	<key>CFBundleVersion</key><string>1</string>
	<key>LSMinimumSystemVersion</key><string>14.4</string>
	<key>LSApplicationCategoryType</key><string>public.app-category.role-playing-games</string>
	<key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
EOF

# ad hoc: inside out, the libraries and the framework before the programs that load them
for f in "$r/"*.dylib "$fw" "$r/xsg-gpu"; do
    codesign --force --sign - "$f"
done
codesign --force --sign - "$out"
codesign --verify --strict "$out"
echo "made $out"

# the disk image: the app and a link to Applications, to drag it there; made without mounting anything
dmg=${out%.app}.dmg
st=$(mktemp -d)
ditto "$out" "$st/$(basename "$out")"
ln -s /Applications "$st/Applications"
rm -f "$dmg"
hdiutil create -quiet -volname "$(basename "${out%.app}")" -srcfolder "$st" -fs HFS+ -format UDZO "$dmg"
rm -rf "$st"
echo "made $dmg"
