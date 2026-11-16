/*
  AudioProfile —— 见 AudioProfile.h 的说明。

  本文件只在 -DENABLE_AUDIO_PROFILE=1 时有内容；关闭时整份代码被预处理掉，
  不产生任何符号与代码尺寸。
*/

#include "AudioProfile.h"

#if ENABLE_AUDIO_PROFILE

#include <Arduino.h>

AudioProfileData g_audioProfile;

void AudioProfile_Print(void)
{
  // 上一次的快照与时间戳。static 保证跨调用保留，用来算「差值」。
  static AudioProfileData prev = {0};
  static uint32_t lastMs = 0;

  const uint32_t nowMs = millis();
  if (nowMs - lastMs < 1000)
  {
    return;
  }
  // 首次调用只记录基准，不打印（此时的差值是「自开机以来」的累计值，没有参考意义）
  if (lastMs == 0)
  {
    lastMs = nowMs;
    prev.sdReadCalls = g_audioProfile.sdReadCalls;
    prev.sdReadBytes = g_audioProfile.sdReadBytes;
    prev.sdLockWaitUs = g_audioProfile.sdLockWaitUs;
    prev.sdReadUs = g_audioProfile.sdReadUs;
    prev.flacDecodeCalls = g_audioProfile.flacDecodeCalls;
    prev.flacDecodeUs = g_audioProfile.flacDecodeUs;
    prev.flacFramesOut = g_audioProfile.flacFramesOut;
    prev.flacBudgetExit = g_audioProfile.flacBudgetExit;
    prev.i2sWriteCalls = g_audioProfile.i2sWriteCalls;
    prev.i2sWriteUs = g_audioProfile.i2sWriteUs;
    return;
  }

  /* 采样与差值：先整体快照，再逐项相减。
     计数只由 core0 累加、这里由 core1 读取，读的过程中某个计数可能刚被加过，
     导致这一次的差值略有偏差 —— 但一秒的窗口里这点偏差可以忽略，
     而我们关心的量级（几万~几十万）远大于它。不去加锁，避免影响音频侧。 */
  const uint32_t sdCalls = g_audioProfile.sdReadCalls;
  const uint32_t sdBytes = g_audioProfile.sdReadBytes;
  const uint32_t sdLock = g_audioProfile.sdLockWaitUs;
  const uint32_t sdIo = g_audioProfile.sdReadUs;
  const uint32_t fCalls = g_audioProfile.flacDecodeCalls;
  const uint32_t fUs = g_audioProfile.flacDecodeUs;
  const uint32_t fOut = g_audioProfile.flacFramesOut;
  const uint32_t fBud = g_audioProfile.flacBudgetExit;
  const uint32_t iCalls = g_audioProfile.i2sWriteCalls;
  const uint32_t iUs = g_audioProfile.i2sWriteUs;

  const uint32_t elapsed = nowMs - lastMs;

  const uint32_t dSdCalls = sdCalls - prev.sdReadCalls;
  const uint32_t dSdBytes = sdBytes - prev.sdReadBytes;
  const uint32_t dSdLock = sdLock - prev.sdLockWaitUs;
  const uint32_t dSdIo = sdIo - prev.sdReadUs;
  const uint32_t dFCalls = fCalls - prev.flacDecodeCalls;
  const uint32_t dFUs = fUs - prev.flacDecodeUs;
  const uint32_t dFOut = fOut - prev.flacFramesOut;
  const uint32_t dBud = fBud - prev.flacBudgetExit;
  const uint32_t dICalls = iCalls - prev.i2sWriteCalls;
  const uint32_t dIUs = iUs - prev.i2sWriteUs;

  // 归一化到「每秒」，这样即使这一轮间隔不是正好 1000ms 也能横向比较
  const uint32_t kbPerSec = (uint32_t)(((uint64_t)dSdBytes * 1000ULL) / (elapsed * 1024ULL));

  Serial.printf("[PROF] sd: rd=%lu/s %luKB/s lock=%luus io=%luus | "
                "flac: dec=%lu/s %luus out=%lu/s bud=%lu | "
                "i2s: %lu/s %luus | win=%lums\n",
                (unsigned long)((uint64_t)dSdCalls * 1000ULL / elapsed),
                (unsigned long)kbPerSec,
                (unsigned long)((uint64_t)dSdLock * 1000ULL / elapsed),
                (unsigned long)((uint64_t)dSdIo * 1000ULL / elapsed),
                (unsigned long)((uint64_t)dFCalls * 1000ULL / elapsed),
                (unsigned long)((uint64_t)dFUs * 1000ULL / elapsed),
                (unsigned long)((uint64_t)dFOut * 1000ULL / elapsed),
                (unsigned long)dBud,
                (unsigned long)((uint64_t)dICalls * 1000ULL / elapsed),
                (unsigned long)((uint64_t)dIUs * 1000ULL / elapsed),
                (unsigned long)elapsed);

  prev.sdReadCalls = sdCalls;
  prev.sdReadBytes = sdBytes;
  prev.sdLockWaitUs = sdLock;
  prev.sdReadUs = sdIo;
  prev.flacDecodeCalls = fCalls;
  prev.flacDecodeUs = fUs;
  prev.flacFramesOut = fOut;
  prev.flacBudgetExit = fBud;
  prev.i2sWriteCalls = iCalls;
  prev.i2sWriteUs = iUs;
  lastMs = nowMs;
}

#endif // ENABLE_AUDIO_PROFILE
