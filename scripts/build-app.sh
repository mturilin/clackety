#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

CONFIG="${1:-release}"
APP_NAME="Clackety"
BUNDLE_ID="com.clackety.app"
BUILD_DIR="$ROOT_DIR/build"
OBJ_DIR="$BUILD_DIR/obj-mac-${CONFIG}"
DIST_DIR="$ROOT_DIR/dist"
APP_DIR="$DIST_DIR/${APP_NAME}.app"
CONTENTS_DIR="$APP_DIR/Contents"
MACOS_DIR="$CONTENTS_DIR/MacOS"
RESOURCES_DIR="$CONTENTS_DIR/Resources"
DEFAULT_CERT_NAME="Clackety Local Dev"
MIN_MACOS="15.0"

if [[ -d "/opt/homebrew/bin" && ":$PATH:" != *":/opt/homebrew/bin:"* ]]; then
    export PATH="/opt/homebrew/bin:$PATH"
fi
if [[ -d "/opt/homebrew/opt/qtbase/bin" && ":$PATH:" != *":/opt/homebrew/opt/qtbase/bin:"* ]]; then
    export PATH="/opt/homebrew/opt/qtbase/bin:$PATH"
fi
if [[ -d "/opt/homebrew/opt/qtbase/lib/pkgconfig" ]]; then
    export PKG_CONFIG_PATH="/opt/homebrew/opt/qtbase/lib/pkgconfig:${PKG_CONFIG_PATH:-}"
fi

if ! command -v pkg-config >/dev/null 2>&1 || ! pkg-config --exists Qt6Widgets; then
    echo "error: Qt6Widgets (qtbase) and pkg-config are required. Run: brew install qtbase pkgconf" >&2
    exit 1
fi
if ! command -v macdeployqt >/dev/null 2>&1; then
    echo "error: macdeployqt not found in PATH." >&2
    exit 1
fi

if [[ -n "${CODESIGN_IDENTITY:-}" ]]; then
    IDENTITY="$CODESIGN_IDENTITY"
elif security find-identity -v -p codesigning 2>/dev/null | grep -Fq "\"${DEFAULT_CERT_NAME}\""; then
    IDENTITY="$DEFAULT_CERT_NAME"
else
    IDENTITY="-"
fi

if [[ ! -f "$ROOT_DIR/Resources/AppIcon.icns" ]]; then
    echo "Generating AppIcon.icns..."
    swift "$ROOT_DIR/scripts/generate-icon.swift"
fi

if [[ "$CONFIG" == "debug" ]]; then
    OPT_FLAGS="-O0 -g"
else
    OPT_FLAGS="-O2"
fi

QT_CFLAGS="$(pkg-config --cflags Qt6Widgets)"
QT_LIBS="$(pkg-config --libs Qt6Widgets)"
APP_VERSION="$(plutil -extract CFBundleShortVersionString raw "$ROOT_DIR/Resources/Info.plist" 2>/dev/null || echo "2.0.3")"
VER_FLAG="-DCLACKETY_VERSION=\"${APP_VERSION}\""
COMMON_WARN="-Wall -Wextra"
MAC_FLAGS="-mmacosx-version-min=${MIN_MACOS}"

echo "Compiling ${APP_NAME} ${APP_VERSION} (${CONFIG}, Qt $(pkg-config --modversion Qt6Widgets))..."
rm -rf "$OBJ_DIR"
mkdir -p "$OBJ_DIR"

compile_c() {
    local src="$1"
    local out="$OBJ_DIR/$(basename "$src" .c).o"
    /usr/bin/cc -std=c11 $OPT_FLAGS $COMMON_WARN -Werror $MAC_FLAGS -pthread "$VER_FLAG" -Isrc -c "$src" -o "$out"
}

compile_m() {
    local src="$1"
    local out="$OBJ_DIR/$(basename "$src" .m).o"
    /usr/bin/cc -x objective-c -fobjc-arc -fobjc-weak $OPT_FLAGS $COMMON_WARN -Werror $MAC_FLAGS -pthread "$VER_FLAG" -Isrc -c "$src" -o "$out"
}

compile_cpp() {
    local src="$1"
    local out="$OBJ_DIR/$(basename "$src" .cpp).o"
    # shellcheck disable=SC2086
    /usr/bin/c++ -std=c++17 -fPIC $OPT_FLAGS $COMMON_WARN $MAC_FLAGS -pthread "$VER_FLAG" -Isrc $QT_CFLAGS -c "$src" -o "$out"
}

compile_c src/core/key_map.c
compile_c src/core/pack.c
compile_c src/core/mixer.c
compile_c src/engine/engine.c
compile_m src/platform/audio_coreaudio.m
compile_m src/platform/platform_macos.m
compile_cpp src/gui/backend_inproc.cpp
compile_cpp src/gui/main.cpp

BIN_PATH="$BUILD_DIR/$APP_NAME"
# shellcheck disable=SC2086
/usr/bin/c++ $MAC_FLAGS -pthread "$OBJ_DIR"/*.o \
    $QT_LIBS \
    -Wl,-rpath,@executable_path/../Frameworks \
    -framework AudioToolbox \
    -framework CoreAudio \
    -framework CoreGraphics \
    -framework CoreFoundation \
    -framework ApplicationServices \
    -framework Carbon \
    -framework AppKit \
    -framework Foundation \
    -framework ServiceManagement \
    -framework UniformTypeIdentifiers \
    -lm \
    -o "$BIN_PATH"

echo "Packaging ${APP_DIR}..."
rm -rf "$APP_DIR"
mkdir -p "$MACOS_DIR" "$RESOURCES_DIR"

cp "$BIN_PATH" "$MACOS_DIR/$APP_NAME"
cp "$ROOT_DIR/Resources/Info.plist" "$CONTENTS_DIR/Info.plist"
cp "$ROOT_DIR/Resources/AppIcon.icns" "$RESOURCES_DIR/AppIcon.icns"
cp "$ROOT_DIR/bin/clackety-import.py" "$RESOURCES_DIR/clackety-import.py"
chmod 755 "$RESOURCES_DIR/clackety-import.py"
if [[ -d "$ROOT_DIR/Resources/Sounds" ]]; then
    cp -R "$ROOT_DIR/Resources/Sounds" "$RESOURCES_DIR/Sounds"
fi
if [[ -f "$ROOT_DIR/LICENSE" ]]; then
    cp "$ROOT_DIR/LICENSE" "$RESOURCES_DIR/LICENSE"
fi
printf 'APPL????' > "$CONTENTS_DIR/PkgInfo"

echo "Deploying Qt6 frameworks into ${APP_DIR}..."
macdeployqt "$APP_DIR" -no-strip -verbose=1

# Prune unneeded Qt6 plugins & frameworks to keep the bundle compact.
rm -rf \
    "$CONTENTS_DIR/PlugIns/sqldrivers" \
    "$CONTENTS_DIR/PlugIns/bearer" \
    "$CONTENTS_DIR/PlugIns/networkinformation" \
    "$CONTENTS_DIR/PlugIns/tls" \
    "$CONTENTS_DIR/PlugIns/printsupport" \
    "$CONTENTS_DIR/PlugIns/imageformats" \
    "$CONTENTS_DIR/PlugIns/iconengines" \
    "$CONTENTS_DIR/PlugIns/platforminputcontexts" \
    "$CONTENTS_DIR/PlugIns/permissions" \
    "$CONTENTS_DIR/Frameworks/libjpeg.8.dylib"

# Ensure no Mach-O inside the bundle still points to /opt/homebrew or /usr/local.
echo "Checking bundled library dependencies..."
fix_homebrew_deps() {
    local pass=0
    local changed=1
    while [[ $changed -eq 1 && $pass -lt 10 ]]; do
        changed=0
        pass=$((pass + 1))
        while IFS= read -r -d '' bin; do
            file -b "$bin" | grep -q "Mach-O" || continue
            local self_id
            self_id="$(otool -D "$bin" 2>/dev/null | sed -n '2p' | awk '{print $1}' || true)"
            if [[ -n "$self_id" && "$self_id" =~ ^/(opt/homebrew|usr/local)/ ]]; then
                local new_id
                if [[ "$bin" == *.framework/* ]]; then
                    local rel="${bin#"$CONTENTS_DIR/Frameworks/"}"
                    new_id="@rpath/$rel"
                else
                    new_id="@executable_path/../Frameworks/$(basename "$bin")"
                fi
                chmod u+w "$bin" 2>/dev/null || true
                install_name_tool -id "$new_id" "$bin" 2>/dev/null
                changed=1
                self_id="$new_id"
            fi

            while IFS= read -r dep; do
                [[ -n "$dep" ]] || continue
                [[ "$dep" == "$self_id" ]] && continue
                local base
                base="$(basename "$dep")"
                local target="$CONTENTS_DIR/Frameworks/$base"
                if [[ "$dep" == *.framework/* ]]; then
                    local fw_rel="${dep#*/lib/}"
                    local fw_name="${fw_rel%%.framework/*}.framework"
                    if [[ ! -d "$CONTENTS_DIR/Frameworks/$fw_name" ]]; then
                        local src_fw="/opt/homebrew/lib/$fw_name"
                        if [[ -d "$src_fw" ]]; then
                            cp -R "$src_fw" "$CONTENTS_DIR/Frameworks/"
                            chmod -R u+w "$CONTENTS_DIR/Frameworks/$fw_name"
                        fi
                    fi
                    if [[ -d "$CONTENTS_DIR/Frameworks/$fw_name" ]]; then
                        chmod u+w "$bin" 2>/dev/null || true
                        install_name_tool -change "$dep" "@executable_path/../Frameworks/$fw_rel" "$bin" 2>/dev/null
                        changed=1
                    fi
                elif [[ -f "$dep" ]]; then
                    if [[ ! -f "$target" ]]; then
                        cp -L "$dep" "$target"
                        chmod 755 "$target"
                        install_name_tool -id "@executable_path/../Frameworks/$base" "$target" 2>/dev/null
                    fi
                    chmod u+w "$bin" 2>/dev/null || true
                    install_name_tool -change "$dep" "@executable_path/../Frameworks/$base" "$bin" 2>/dev/null
                    changed=1
                fi
            done < <(otool -L "$bin" | tail -n +2 | awk '{print $1}' | grep -E '^/(opt/homebrew|usr/local)/' || true)
        done < <(find "$APP_DIR" -type f \( -perm -111 -o -name '*.dylib' -o -name '*.so' \) -print0)
    done
}
fix_homebrew_deps

# Verify zero external Homebrew/usr-local references remain (including LC_ID_DYLIB).
BAD_DEPS=""
while IFS= read -r -d '' bin; do
    file -b "$bin" | grep -q "Mach-O" || continue
    hits="$(otool -L "$bin" | tail -n +2 | awk '{print $1}' | grep -E '^/(opt/homebrew|usr/local)/' || true)"
    if [[ -n "$hits" ]]; then
        BAD_DEPS+="$bin:\n$hits\n"
    fi
done < <(find "$APP_DIR" -type f \( -perm -111 -o -name '*.dylib' -o -name '*.so' \) -print0)

if [[ -n "$BAD_DEPS" ]]; then
    echo -e "error: unresolved external library references remain in ${APP_DIR}:\n${BAD_DEPS}" >&2
    exit 1
fi

# Strip any existing ad-hoc signatures and re-sign cleanly inside-out.
echo "Signing ${APP_NAME}.app (identity: ${IDENTITY})..."
while IFS= read -r -d '' lib; do
    chmod u+w "$lib" 2>/dev/null || true
    codesign --force --sign "$IDENTITY" --timestamp=none "$lib"
done < <(find "$CONTENTS_DIR/Frameworks" "$CONTENTS_DIR/PlugIns" -type f \( -name '*.dylib' -o -name '*.so' \) -print0 2>/dev/null)

if [[ -d "$CONTENTS_DIR/Frameworks" ]]; then
    for fw in "$CONTENTS_DIR/Frameworks"/*.framework; do
        [[ -d "$fw" ]] || continue
        codesign --force --sign "$IDENTITY" --timestamp=none "$fw"
    done
fi

codesign \
    --force \
    --sign "$IDENTITY" \
    --timestamp=none \
    --identifier "$BUNDLE_ID" \
    --entitlements "$ROOT_DIR/Resources/Clackety.entitlements" \
    "$APP_DIR"

codesign --verify --deep --strict "$APP_DIR"
SIZE="$(du -sh "$APP_DIR" | awk '{print $1}')"
echo "Done: $APP_DIR ($SIZE)"
