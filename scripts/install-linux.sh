#!/usr/bin/env bash
set -euo pipefail

# Installs Clackety on Linux (CachyOS / Arch / Omarchy on ARM64 & x86_64).
# Uses native PipeWire (64-frame / 1.33 ms quantum) when libpipewire-0.3 is present,
# otherwise falls back to ALSA. Automatically builds the shared Qt6 GUI when qt6-base is installed.

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PREFIX="${PREFIX:-/usr/local}"

echo "==> Building Clackety ($(uname -m))..."
make -C "$ROOT_DIR" clean
make -C "$ROOT_DIR" all
make -C "$ROOT_DIR" test

echo "==> Installing to ${PREFIX}..."
sudo make -C "$ROOT_DIR" PREFIX="$PREFIX" install

USER_UNIT_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
mkdir -p "$USER_UNIT_DIR"
sed "s|/usr/bin/clacketyd|${PREFIX}/bin/clacketyd|g" \
    "$ROOT_DIR/packaging/linux/clackety.service" > "$USER_UNIT_DIR/clackety.service"

if ! id -nG "$USER" | tr ' ' '\n' | grep -qx input; then
    echo ""
    echo "==> Input permission required:"
    echo "    Run:  sudo usermod -aG input $USER"
    echo "    Then log out and back in so Clackety can read /dev/input/event*."
fi

echo ""
echo "==> Starting systemd user service..."
systemctl --user daemon-reload || true
systemctl --user enable --now clackety.service || true

echo ""
echo "Done! Useful commands:"
echo "  clackety-gui              # open native Qt6 GUI & KDE system tray"
echo "  clackety status           # check active pack & audio backend"
echo "  clackety menu             # open Walker / wofi / fzf switch picker"
echo "  clackety toggle           # mute / unmute"
echo "  clackety import pack.zip  # import any Mechvibes v1/v2 pack"
echo ""
echo "Omarchy / Hyprland & Waybar snippets:"
echo "  $ROOT_DIR/packaging/linux/hyprland.conf"
echo "  $ROOT_DIR/packaging/linux/waybar-module.jsonc"
