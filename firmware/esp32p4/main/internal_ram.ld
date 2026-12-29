/* The internal RAM left for the heap: task stacks and the display and camera
 * drivers take theirs from it at start. With too little of it the board
 * restarts for ever with a dark screen, and nothing says why. The limit is
 * where the last build that ran before 99f9fa5 had it. Large buffers belong in
 * the PSRAM (EXT_RAM_BSS_ATTR). */
ASSERT(_heap_start <= 0x4FF8D000, "Too little internal RAM left for the heap: see main/internal_ram.ld")
