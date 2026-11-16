/*
  AlbumArtStore —— 见 AlbumArtStore.h 的说明。
*/

#include "AlbumArtStore.h"

#include <Arduino.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

namespace AlbumArtStore
{

static uint8_t *s_picData = nullptr;
static size_t s_picSize = 0;
static uint32_t s_picRevision = 0;
static SemaphoreHandle_t s_picMux = nullptr;

static SemaphoreHandle_t mutex()
{
    if (s_picMux == nullptr)
    {
        s_picMux = xSemaphoreCreateMutex();
    }
    return s_picMux;
}

const uint8_t *data() { return s_picData; }
size_t size() { return s_picSize; }
uint32_t revision() { return s_picRevision; }

bool lock(uint32_t timeoutMs)
{
    SemaphoreHandle_t m = mutex();
    if (m == nullptr)
    {
        return false;
    }
    /* 【注意】不要写 pdMS_TO_TICKS(timeoutMs) 就完事：
       pdMS_TO_TICKS(0xFFFFFFFF) 在 32 位下会溢出成别的值，
       「无限等待」会变成「等一小会儿就放弃」。这里显式区分。 */
    TickType_t ticks = (timeoutMs == ALBUMART_WAIT_FOREVER)
                           ? portMAX_DELAY
                           : pdMS_TO_TICKS(timeoutMs);
    return xSemaphoreTake(m, ticks) == pdTRUE;
}

void unlock()
{
    if (s_picMux != nullptr)
    {
        xSemaphoreGive(s_picMux);
    }
}

void release()
{
    lock(ALBUMART_WAIT_FOREVER);
    if (s_picData)
    {
        heap_caps_free(s_picData);
        s_picData = nullptr;
    }
    s_picSize = 0;
    unlock();
}

bool store(const uint8_t *picData, size_t len)
{
    /* 过滤异常长度：至少要有图片头（JPEG 是 FFD8，PNG 是 89504E47，8 字节够判断），
       且不超过 ALBUMART_MAX_BYTES。 */
    if (picData == nullptr || len < 8)
    {
        return false;
    }
    if (len > ALBUMART_MAX_BYTES)
    {
        /* 明确报出来。以前这里是静默 return，用户只能看到「封面没出来」，
           完全不知道是尺寸超限还是格式不支持。 */
        Serial.printf("[ART] 封面过大已丢弃: %u 字节（上限 %u 字节）\n",
                      (unsigned)len, (unsigned)ALBUMART_MAX_BYTES);
        return false;
    }

    uint8_t *buf = (uint8_t *)heap_caps_malloc(len, MALLOC_CAP_SPIRAM);
    if (buf == nullptr)
    {
        buf = (uint8_t *)heap_caps_malloc(len, MALLOC_CAP_8BIT);
    }
    if (buf == nullptr)
    {
        Serial.printf("[ART] 封面缓冲分配失败: %u 字节\n", (unsigned)len);
        return false;
    }
    memcpy(buf, picData, len);

    // 先分配成功再进锁替换，避免在锁内做耗时的 malloc/copy
    lock(ALBUMART_WAIT_FOREVER);
    if (s_picData)
    {
        heap_caps_free(s_picData);
    }
    s_picData = buf;
    s_picSize = len;
    s_picRevision++;
    unlock();
    return true;
}

} // namespace AlbumArtStore
