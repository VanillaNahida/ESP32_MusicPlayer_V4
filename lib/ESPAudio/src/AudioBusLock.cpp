#include "AudioBusLock.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static SemaphoreHandle_t s_busMutex = nullptr;

void AudioBusInit(void)
{
    if (s_busMutex == nullptr)
    {
        s_busMutex = xSemaphoreCreateMutex();
    }
}

void AudioBusLock(void)
{
    if (s_busMutex != nullptr)
    {
        xSemaphoreTake(s_busMutex, portMAX_DELAY);
    }
}

void AudioBusUnlock(void)
{
    if (s_busMutex != nullptr)
    {
        xSemaphoreGive(s_busMutex);
    }
}
