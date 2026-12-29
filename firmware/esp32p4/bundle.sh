#!/bin/sh
# Collects a build into a folder a web flasher or esptool can use:
#   ./bundle.sh build firmware-guition-7
#   cd firmware-guition-7 && esptool --chip esp32p4 write-flash $(cat flash_args)
# With reset-cover as a third argument it also blanks the calculator cover's code.
set -eu
build=$1 out=$2 reset=${3:-}
mkdir -p "$out"
cp "$build/bootloader/bootloader.bin" "$build/partition_table/partition-table.bin" \
   "$build/goldfish.bin" "$build/flasher_args.json" "$build/flash_args" "$out/"
# The folder is flat.
sed -i 's#bootloader/bootloader.bin#bootloader.bin#; s#partition_table/partition-table.bin#partition-table.bin#' \
    "$out/flash_args" "$out/flasher_args.json"
if [ "$reset" = reset-cover ]; then
    head -c 4096 /dev/zero | tr '\0' '\377' > "$out/cover-blank.bin"   # `cover` in partitions.csv
    echo "0x610000 cover-blank.bin" >> "$out/flash_args"
    sed -i 's#"flash_files" *: *{#&\n        "0x610000" : "cover-blank.bin",#' "$out/flasher_args.json"
    grep -q cover-blank "$out/flasher_args.json"
fi
(cd "$out" && sha256sum -- *.bin > SHA256SUMS && cat SHA256SUMS)
