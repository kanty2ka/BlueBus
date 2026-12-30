#!/usr/bin/env bash
# Build the BlueBus application only. XC16 v2.10 and PIC24F-GA-GB_DFP 1.9.336.
set -euo pipefail
: "${XC16_DFP:?Set XC16_DFP to the xc16 directory of the device pack}"
dfp=$(cd "$XC16_DFP" && pwd)
cd "$(dirname "$0")/../firmware/application"
out="$PWD/build/xc16"
mkdir -p "$out"
target=(-mcpu=24FJ1024GA606 "-mdfp=$dfp" -omf=elf)
model=(-mlarge-code -mlarge-data -mlarge-scalar -msmart-io=1)
objects=()

# Follow the MPLAB project order, including the assembly source.
while IFS= read -r source; do
    obj="$out/${source//\//_}.o"
    objects+=("$obj")
    if [[ $source == *.c ]]; then
        # Leave the single 32 KiB auto-PSV page for the existing locales.
        extra=()
        if [[ $source == ui/mid_menu.c ]]; then extra+=(-mconst-in-data); fi
        xc16-gcc "${target[@]}" -c "${model[@]}" "${extra[@]}" -O1 -Wall -Wcast-align -Werror -o "$obj" "$source"
    else
        xc16-gcc "${target[@]}" -c -o "$obj" "$source"
    fi
done < <(sed -nE 's#^.*<itemPath>([^<]+\.[cs])</itemPath>.*#\1#p' nbproject/configurations.xml)

xc16-gcc "${target[@]}" "${model[@]}" -o "$out/bluebus.elf" "${objects[@]}" \
    -Wl,--script=application.gld,--stack=16,--stackguard=16,--check-sections,--data-init \
    -Wl,--pack-data,--handles,--isr,--no-gc-sections,--fill-upper=0,--no-force-link \
    -Wl,--smart-io,--report-mem,-Map="$out/bluebus.map",--cref
cd "$out"
xc16-bin2hex bluebus.elf -a
printf 'Application image: %s/bluebus.hex\n' "$out"
