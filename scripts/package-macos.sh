#!/bin/zsh
# The macOS package of a release, made by hand from build-qt/ (Homebrew's
# Qt): Singularity.app with its frameworks (macdeployqt, then every
# /opt/homebrew path left rewritten into the bundle), Qt's Italian texts,
# signed ad hoc, in a disk image with a link to Applicazioni.
#
#   zsh scripts/package-macos.sh v0.1.0 [work folder]
# The tag must match the version in CMakeLists.txt (project(... VERSION x)).
set -e
cd "${0:A:h}/.."
TAG=${1:?"the release's tag, e.g. v0.1.0"}
WORK=${2:-build-qt/package}
VERSION=$(sed -n 's/^project(singularity VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
[[ "v$VERSION" == "$TAG" ]] || { echo "the tag $TAG is not v$VERSION (CMakeLists.txt)"; exit 1; }

cmake --build build-qt -j8 >/dev/null
build-qt/sing-tests | tail -1
python3 scripts/i18n.py check | tail -1

P=$WORK/Singularity
A=$P/Singularity.app
[[ -d $WORK ]] && /bin/rm -rf -- "$WORK"
mkdir -p $P
cp -R build-qt/Singularity.app $P/
QT=$(brew --prefix qt)
"$QT/bin/macdeployqt" $A >/dev/null 2>&1
find $A -iname "*virtualkeyboard*" -prune -exec /bin/rm -rf {} + 2>/dev/null || true
# the windowless platform too: the package's own check below runs the demo with it
cp "$QT/share/qt/plugins/platforms/libqoffscreen.dylib" $A/Contents/PlugIns/platforms/
# Qt's own buttons and dialogs in every language but English (Lang.cpp reads Resources/translations)
mkdir -p $A/Contents/Resources/translations
for l in it fr de es pl; do cp "$QT/share/qt/translations/qtbase_$l.qm" $A/Contents/Resources/translations/; done

fix() {  # a Mach-O file, the frameworks' folder as it sees it
  local f=$1 F=$2 dep rp id base
  for dep in $(otool -L "$f" | tail -n +2 | awk '{print $1}' | grep "^/opt/homebrew"); do
    if [[ "$dep" == *.framework/* ]]; then base=$(echo "$dep" | grep -o "[^/]*\.framework/.*"); else base=$(basename $dep); fi
    install_name_tool -change "$dep" "$F/$base" "$f" 2>/dev/null || true
  done
  for rp in $(otool -l "$f" | grep -A2 LC_RPATH | awk '/path \/opt\/homebrew/{print $2}'); do
    install_name_tool -delete_rpath "$rp" "$f" 2>/dev/null || true
  done
  id=$(otool -D "$f" | tail -n +2 | grep "^/opt/homebrew" || true)
  if [[ -n "$id" ]]; then
    base=$(echo "$id" | grep -o "[^/]*\.framework/.*" || true); [[ -z "$base" ]] && base=$(basename $id)
    install_name_tool -id "$F/$base" "$f" 2>/dev/null || true
  fi
}
find $A -type f | while read f; do file -b "$f" | grep -q Mach-O && fix "$f" @executable_path/../Frameworks; done
left=$(find $A -type f | while read f; do file -b "$f" | grep -q Mach-O || continue
  (otool -L "$f"; otool -l "$f") | grep -q "/opt/homebrew" && echo "$f"; done)
[[ -n "$left" ]] && { echo "still pointing into /opt/homebrew:"; echo "$left"; exit 1; }
codesign --force --deep -s - $A 2>/dev/null
codesign -v $A

# the package on its own: the demo run with Homebrew's Qt out of reach
SHOTS=$WORK/check
mkdir -p $SHOTS
DYLD_FRAMEWORK_PATH= QT_PLUGIN_PATH= QT_QPA_PLATFORM=offscreen \
  $A/Contents/MacOS/Singularity --demo-shots $SHOTS "$PWD/tests/data" 2>/dev/null | grep "\[demo\]" || true
[[ -f $SHOTS/7-butler-volmer.png ]] || { echo "the packaged app did not run the demo"; exit 1; }
DYLD_FRAMEWORK_PATH= QT_PLUGIN_PATH= QT_QPA_PLATFORM=offscreen $A/Contents/MacOS/Singularity --check-updates 2>/dev/null ||
  { echo "the packaged app cannot reach GitHub"; exit 1; }
/bin/rm -rf -- "$SHOTS" $A/../debug "$WORK/debug"

ln -s /Applications $P/Applicazioni
DMG=$WORK/Singularity-$TAG-macos.dmg
hdiutil create -quiet -volname "Singularity $VERSION" -srcfolder $P -ov -format UDZO $DMG
echo "$DMG $(du -h $DMG | cut -f1) version $(plutil -extract CFBundleShortVersionString raw $A/Contents/Info.plist)"
