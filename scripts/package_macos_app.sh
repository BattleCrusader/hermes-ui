#!/bin/bash
# Copyright 2026 The Hermes Qt Spike Authors.
#
# Builds a Finder-launchable "Hermes UI.app" from the CMake build tree.
#
# The CMake build already produces a bundle-shaped target (build/hermes_ui.app),
# but it is a development artifact: it links Homebrew's Qt by absolute path and
# it lives inside a build directory nobody double-clicks. This script turns it
# into a self-contained app (Qt frameworks, plugins and icon inside the bundle),
# ad-hoc signs it, and optionally installs it where Spotlight and Launchpad find
# it.
#
# Usage:
#   scripts/package_macos_app.sh                 # -> dist/Hermes UI.app
#   scripts/package_macos_app.sh --install       # -> ~/Applications/Hermes UI.app
#   scripts/package_macos_app.sh --install --system   # -> /Applications
#   scripts/package_macos_app.sh --no-deploy --no-sign # fast, needs Homebrew Qt
#
# Flags:
#   --build        run cmake --build first (Release)
#   --no-deploy    skip macdeployqt (the app still needs Homebrew Qt at runtime)
#   --no-sign      skip the ad-hoc codesign pass
#   --install      copy the finished app to an Applications folder
#   --system       with --install: use /Applications instead of ~/Applications
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build_dir="${HERMES_UI_BUILD_DIR:-${repo_root}/build}"
dist_dir="${HERMES_UI_DIST_DIR:-${repo_root}/dist}"
source_app="${build_dir}/hermes_ui.app"
app_name="Hermes UI"
dest_app="${dist_dir}/${app_name}.app"
icon_source="${repo_root}/resources/Hermes.icns"

do_build=0
do_deploy=1
do_sign=1
do_install=0
system_wide=0

while [ $# -gt 0 ]; do
  case "$1" in
    --build) do_build=1 ;;
    --no-deploy) do_deploy=0 ;;
    --no-sign) do_sign=0 ;;
    --install) do_install=1 ;;
    --system) system_wide=1 ;;
    -h|--help)
      sed -n '3,24p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
      exit 0
      ;;
    *)
      echo "unknown flag: $1" >&2
      exit 2
      ;;
  esac
  shift
done

if [ "$do_build" = "1" ]; then
  echo "==> building hermes_ui"
  cmake --build "$build_dir" --config Release -j"$(sysctl -n hw.ncpu)"
fi

if [ ! -d "$source_app" ]; then
  echo "missing bundle: $source_app" >&2
  echo "build it first: cmake --build build" >&2
  exit 1
fi

echo "==> assembling $dest_app"
rm -rf "$dest_app"
mkdir -p "$dist_dir"
# ditto keeps the bundle's metadata (and its signature) intact.
ditto "$source_app" "$dest_app"

# The icon and plist are copied explicitly so a hand-assembled bundle is still
# correct when macdeployqt is skipped.
mkdir -p "${dest_app}/Contents/Resources"
if [ -f "$icon_source" ]; then
  cp "$icon_source" "${dest_app}/Contents/Resources/Hermes.icns"
else
  echo "warning: $icon_source is missing; the app gets the generic icon" >&2
fi
# The build tree's plist is the authoritative one: CMake fills in the version and
# build number from the project and the commit. Copying the source template here
# would put "@HERMES_UI_VERSION@" on the user's disk.
built_plist="${source_app}/Contents/Info.plist"
if [ ! -f "$built_plist" ]; then
  echo "error: $built_plist is missing; run with --build or build first" >&2
  exit 1
fi
cp "$built_plist" "${dest_app}/Contents/Info.plist"
if grep -q '@HERMES_UI_' "${dest_app}/Contents/Info.plist"; then
  echo "error: ${dest_app} carries unconfigured version placeholders" >&2
  exit 1
fi
plutil -lint "${dest_app}/Contents/Info.plist" >/dev/null
app_version="$(plutil -extract CFBundleShortVersionString raw -o - \
  "${dest_app}/Contents/Info.plist")"
app_build="$(plutil -extract CFBundleVersion raw -o - \
  "${dest_app}/Contents/Info.plist")"

if [ "$do_deploy" = "1" ]; then
  deployqt=""
  if command -v macdeployqt >/dev/null 2>&1; then
    deployqt="$(command -v macdeployqt)"
  elif command -v brew >/dev/null 2>&1 &&
       [ -x "$(brew --prefix qt 2>/dev/null)/bin/macdeployqt" ]; then
    deployqt="$(brew --prefix qt)/bin/macdeployqt"
  fi
  if [ -n "$deployqt" ]; then
    echo "==> embedding Qt frameworks and plugins"
    # macdeployqt reports "Cannot resolve rpath" for plugins this app never
    # loads (QtPdf, VirtualKeyboard, extra image codecs). Those are noise; a
    # real failure is still reported below.
    if deploy_log="$("$deployqt" "$dest_app" 2>&1)"; then :; else
      echo "warning: macdeployqt reported a failure" >&2
    fi
    printf '%s\n' "$deploy_log" |
      grep -Ev "Cannot resolve rpath|^ERROR:  using QList|^$" || true
  else
    echo "warning: macdeployqt not found; the app will use Homebrew's Qt" >&2
  fi
fi

if [ "$do_sign" = "1" ]; then
  echo "==> ad-hoc signing"
  # A stable, ad-hoc signature is what lets Notification Center attribute the
  # app to its bundle instead of to the terminal that launched it.
  codesign --force --deep --sign - "$dest_app" >/dev/null 2>&1 ||
    echo "warning: codesign failed; notifications may not be attributed" >&2
fi

# Finder caches the icon by path+mtime; touching the bundle and refreshing the
# LaunchServices record makes a rebuilt app show its new icon immediately.
touch "$dest_app"
/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister \
  -f "$dest_app" >/dev/null 2>&1 || true

if [ "$do_install" = "1" ]; then
  if [ "$system_wide" = "1" ]; then
    install_dir="/Applications"
  else
    install_dir="${HOME}/Applications"
  fi
  mkdir -p "$install_dir"
  installed="${install_dir}/${app_name}.app"
  # Never replace an app this script did not build: the Electron Hermes client
  # and this Qt client can otherwise share a destination name.
  if [ -d "$installed" ]; then
    existing_id="$(plutil -extract CFBundleIdentifier raw -o - \
      "${installed}/Contents/Info.plist" 2>/dev/null || true)"
    if [ "$existing_id" != "com.nousresearch.hermes.ui" ]; then
      echo "refusing to replace $installed (identifier: ${existing_id:-unknown})" >&2
      exit 1
    fi
  fi
  echo "==> installing to $installed"
  if pgrep -f "${installed}/Contents/MacOS/hermes_ui" >/dev/null 2>&1; then
    echo "warning: ${app_name} is running from $installed; quit it first" >&2
  fi
  rm -rf "$installed"
  ditto "$dest_app" "$installed"
  /System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister \
    -f "$installed" >/dev/null 2>&1 || true
  echo "done: $installed (version ${app_version}, build ${app_build})"
  echo "open it with: open \"$installed\""
else
  echo "done: $dest_app (version ${app_version}, build ${app_build})"
  echo "open it with: open \"$dest_app\""
fi
