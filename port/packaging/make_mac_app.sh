#!/bin/sh
# Package the PC port for macOS (arm64) as one app, signed ad hoc.  See port/docs/PACKAGING.md.
#
#   port/packaging/make_mac_app.sh GAME GPU_BUILD [OUT]
#
#   GAME       the 64-bit game: x32/xsg linked on the Mac from the objects lowered for arm64-apple-macos (X32.md)
#   GPU_BUILD  the xsg-gpu build folder (MACOS.md): xsg-gpu with the Vulkan loader, both drivers and SDL3 next to it
#   OUT        default: ./Xenosaga Episode I.app
#
# The game starts its renderer as <its folder>/gpu/xsg-gpu: the app is Contents/MacOS/xsg and Contents/MacOS/gpu, a
# link to Contents/Resources/gpu, which holds the build folder's files as they are (the drivers' manifests point at
# ../../; codesign wants no such data files among the programs in Contents/MacOS).
# The binaries hold none of the game's bytes: the game reads them from the player's own disc image.
set -eu
[ $# -ge 2 ] || { sed -n '4,8p' "$0"; exit 2; }
game=$1 gpu=$2 out=${3:-"Xenosaga Episode I.app"}
for f in "$game" "$gpu/xsg-gpu"; do [ -x "$f" ] || { echo "missing $f" >&2; exit 1; }; done
file "$game" | grep -q 'Mach-O 64-bit executable arm64' || { echo "$game is not an arm64 Mach-O program" >&2; exit 1; }

rm -rf "$out"
r="$out/Contents/Resources/gpu"
mkdir -p "$out/Contents/MacOS" "$r/vulkan"
cp "$game" "$out/Contents/MacOS/xsg"
ln -s ../Resources/gpu "$out/Contents/MacOS/gpu"
cp "$gpu/xsg-gpu" "$gpu"/*.dylib "$r/"
cp -R "$gpu/vulkan/icd.d" "$r/vulkan/"
# runtime data (port/assets: input prompt icons, the upscaler's weights): xsg-gpu looks in <its folder>/../share/xsg
mkdir -p "$out/Contents/Resources/share/xsg"
cp -R "$(dirname "$0")/../assets/." "$out/Contents/Resources/share/xsg/"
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

cat > "$out/Contents/Info.plist" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleExecutable</key><string>xsg</string>
	<key>CFBundleIdentifier</key><string>org.xsgport.xsg</string>
	<key>CFBundleName</key><string>Xenosaga Episode I</string>
	<key>CFBundleDisplayName</key><string>Xenosaga Episode I</string>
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
