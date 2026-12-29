// The calculator cover's code: the one thing this firmware ever saves. It has a
// sector of flash to itself (partitions.csv), blank unless the cover is on.
#include "esp_partition.h"
#include "qrscan.h"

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
