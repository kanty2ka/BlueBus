#!/usr/bin/env bash
# Run from any directory. No hardware, serial port or XC16 installation needed.
set -euo pipefail
cd "$(dirname "$0")"
src=../../firmware/application
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
# Replace the PIC24-only RESET instruction in a temporary copy.
sed 's/__asm__ volatile("RESET");/abort();/' "$src/lib/utils.c" > "$out/utils.c"
gcc -std=gnu11 -O0 -g -I. -I"$src" -iquote "$src/lib" \
    -ffunction-sections -fdata-sections -Wl,--gc-sections -no-pie \
    -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
    test.c "$out/utils.c" "$src"/ui/{cli,cli_diagnostics,cli_mba,cli_menu,mid,mid_menu,menu/menu_singleline}.c "$src"/lib/bt/*.c \
    "$src"/handler/handler_bt.c "$src"/lib/{bt,ibus,config,log,event,timer,char_queue,pcm51xx,locale,wm88xx}.c \
    -lm -o "$out/test"
"$out/test"
