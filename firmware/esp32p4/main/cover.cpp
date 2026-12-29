#include "qrscan.h"
#include "sdkconfig.h"

#if CONFIG_GOLDFISH_DUAL_BOOT
// Kern asks for the code at start and has the setting. It leaves the code in two
// scratch registers that survive a restart but not a power cut (Kern's
// main/core/dual_boot.c). ESP-IDF and the ROM use those up to 11 (rom/rtc.h).
#include "esp_system.h"
#include "soc/lp_system_reg.h"
#include "soc/soc.h"
#include "ui.h"

uint32_t platform_cover_code() {
    const uint32_t code = REG_READ(LP_SYSTEM_REG_LP_STORE14_REG);
    return code == (REG_READ(LP_SYSTEM_REG_LP_STORE15_REG) ^ 0x4B474631u) ? code : 0;   // "KGF1"
}

bool platform_cover_save(uint32_t) { return false; }

// Goldfish never confirms its start to the bootloader, whose rollback therefore
// starts Kern the next time, whatever the reason for it.
void platform_reboot_to_kern() { esp_restart(); }

#else
// The calculator cover's code: the one thing this firmware ever saves. It has a
// sector of flash to itself (partitions.csv), blank unless the cover is on.
#include "esp_partition.h"

struct Saved { uint32_t magic, code, check; };
constexpr uint32_t MAGIC = 0x434F5631;   // "COV1"

static const esp_partition_t *sector() {
    return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, esp_partition_subtype_t(0x40), "cover");
}

uint32_t platform_cover_code() {
    const esp_partition_t *p = sector();
    Saved s;
    if (!p || esp_partition_read(p, 0, &s, sizeof(s)) != ESP_OK) return 0;
    return s.magic == MAGIC && s.check == ~s.code ? s.code : 0;
}

bool platform_cover_save(uint32_t code) {
    const esp_partition_t *p = sector();
    if (!p || esp_partition_erase_range(p, 0, p->size) != ESP_OK) return false;
    const Saved s = {MAGIC, code, ~code};
    if (code && esp_partition_write(p, 0, &s, sizeof(s)) != ESP_OK) return false;
    return platform_cover_code() == code;
}
#endif
