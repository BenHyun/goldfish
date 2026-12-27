#!/bin/sh
# Collects a build into a folder a web flasher or esptool can use:
#   ./bundle.sh build firmware-guition-7
#   cd firmware-guition-7 && esptool --chip esp32p4 write-flash $(cat flash_args)
set -eu
build=$1 out=$2
mkdir -p "$out"
cp "$build/bootloader/bootloader.bin" "$build/partition_table/partition-table.bin" \
   "$build/goldfish.bin" "$build/flasher_args.json" "$build/flash_args" "$out/"
# The folder is flat.
sed -i 's#bootloader/bootloader.bin#bootloader.bin#; s#partition_table/partition-table.bin#partition-table.bin#' \
    "$out/flash_args" "$out/flasher_args.json"
(cd "$out" && sha256sum -- *.bin > SHA256SUMS && cat SHA256SUMS)
