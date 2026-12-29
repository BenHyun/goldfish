// One slow job beside the screen's task: reading a dot plate takes seconds.
#include <string.h>
#include <atomic>
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "qrscan.h"

constexpr size_t STACK = 16 * 1024;   // what Kern gives the same reader
static uint8_t *stack;                // internal RAM, only while there is a job
static StaticTask_t tcb;
static TaskHandle_t task;
static void (*work)();
static std::atomic<bool> finished;

static void run(void *) {
    work();
    finished = true;
    vTaskSuspend(nullptr);   // platform_aside_done() takes it from here
}

bool platform_aside_start(void (*job)()) {
    platform_aside_wait();
    stack = (uint8_t *)heap_caps_malloc(STACK, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!stack) return false;
    work = job;
    finished = false;
    task = xTaskCreateStaticPinnedToCore(run, "aside", STACK, nullptr, 1, stack, &tcb, 1);
    if (task) return true;
    free(stack);
    stack = nullptr;
    return false;
}

bool platform_aside_done() {
    if (!task) return true;
    if (!finished || eTaskGetState(task) != eSuspended) return false;
    vTaskDelete(task);   // suspended, so gone at once: its stack is free to wipe
    task = nullptr;
    memset(stack, 0, STACK);
    __asm__ volatile("" : : "r"(stack) : "memory");
    free(stack);
    stack = nullptr;
    return true;
}

void platform_aside_wait() {
    while (!platform_aside_done()) vTaskDelay(pdMS_TO_TICKS(5));
}
