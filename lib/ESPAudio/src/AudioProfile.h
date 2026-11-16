/*
  AudioProfile —— 音频链路性能埋点（诊断用，默认关闭）

  【用途】
  高解析度 FLAC（96kHz/24bit）播放时出现断续/爆音。要判断瓶颈到底在
  「SD 取数」「FLAC 解码」还是「I2S 写入」，只能实测各环节耗时。

  【为什么不能直接在音频任务里打印】
  Serial.printf 一行约 13ms（115200bps）。音频任务跑在 core0 且是最高优先级，
  在它里面打印会**自己制造欠载** —— 测出来的就是打印造成的卡顿，数据失真。
  所以这里只做两件事：
    · 计数器：由音频侧（core0）累加，只做 `+=`，无锁无打印；
    · 打印：由主循环（core1，src/main.cpp 的 loop()）每秒调用一次，
            打印「与上一秒的差值」，因此计数器只增不减、不需要跨核复位。
  计数器是 32 位且每秒清零语义（实际是取差值），不会溢出。

  【开关】
  -DENABLE_AUDIO_PROFILE=1 打开（见 platformio.ini）。
  关闭时下面的宏全部展开成 ((void)0)，零开销、零代码尺寸影响。

  【怎么读输出】
    [PROF] sd: rd=48/s 388KB/s lock=8200us io=310000us | flac: dec=1800/s 640000us out=96000/s bud=0 | i2s: 96000/s 210000us

    sd.rd   每秒 read() 调用次数，多说明小块读频繁
    sd.KB/s 实际吞吐，96kHz/24bit 立体声需要约 388KB/s
    sd.lock 每秒等待 SPI 总线锁的累计微秒（被 TFT 刷屏抢占的程度）
    sd.io   每秒真正在锁内读 SD 的累计微秒
    flac.dec  每秒解码调用次数
    flac.decUs 每秒解码累计微秒（满 1000000 = 占满一个核）
    flac.out  每秒推给输出的立体声帧数 —— 必须达到采样率，低于 96000 必然断续
    flac.bud  触及 20ms/4096 样本预算而提前退出的次数，非 0 说明解码跟不上
    i2s.calls 每秒 i2s_channel_write 次数
    i2s.us    每秒写入累计微秒
*/
#ifndef AUDIOPROFILE_H
#define AUDIOPROFILE_H

#include <stdint.h>

#if ENABLE_AUDIO_PROFILE

struct AudioProfileData
{
  // ── SD 取数（AudioFileSourceFS::read）──
  volatile uint32_t sdReadCalls;  // read() 调用次数
  volatile uint32_t sdReadBytes;  // 累计读到的字节
  volatile uint32_t sdLockWaitUs; // 等 SPI 总线锁的累计微秒
  volatile uint32_t sdReadUs;     // 锁内实际读的累计微秒

  // ── FLAC 解码（AudioGeneratorFLAC::loop）──
  volatile uint32_t flacDecodeCalls; // process_single 调用次数
  volatile uint32_t flacDecodeUs;    // 解码累计微秒
  volatile uint32_t flacFramesOut;   // 已推给输出的立体声帧数
  volatile uint32_t flacBudgetExit;  // 因预算提前退出的次数

  // ── I2S 写入（AudioOutputI2S::ConsumeSample）──
  volatile uint32_t i2sWriteCalls; // i2s_channel_write 调用次数
  volatile uint32_t i2sWriteUs;    // 写入累计微秒
};

extern AudioProfileData g_audioProfile;

/* 由 core1 主循环反复调用；内部按 1000ms 节流，未到点立即返回。 */
void AudioProfile_Print(void);

// ── SD 取数埋点 ──
#define AUDIO_PROFILE_SD_BEGIN() uint32_t _apT0 = micros()
#define AUDIO_PROFILE_SD_LOCKED() (g_audioProfile.sdLockWaitUs += (micros() - _apT0))
#define AUDIO_PROFILE_SD_IO_DONE() (g_audioProfile.sdReadUs += (micros() - _apT1))
#define AUDIO_PROFILE_SD_IO_BEGIN() uint32_t _apT1 = micros()
#define AUDIO_PROFILE_SD_BYTES(n)                       \
  do                                                    \
  {                                                     \
    g_audioProfile.sdReadBytes += (uint32_t)(n);        \
    g_audioProfile.sdReadCalls++;                       \
  } while (0)

// ── FLAC 解码埋点 ──
#define AUDIO_PROFILE_FLAC_BEGIN() uint32_t _apD0 = micros()
#define AUDIO_PROFILE_FLAC_DONE()                       \
  do                                                    \
  {                                                     \
    g_audioProfile.flacDecodeUs += (micros() - _apD0);  \
    g_audioProfile.flacDecodeCalls++;                   \
  } while (0)
#define AUDIO_PROFILE_FLAC_FRAME_OUT() (g_audioProfile.flacFramesOut++)
#define AUDIO_PROFILE_FLAC_BUDGET_EXIT() (g_audioProfile.flacBudgetExit++)

// ── I2S 写入埋点 ──
#define AUDIO_PROFILE_I2S_BEGIN() uint32_t _apI0 = micros()
#define AUDIO_PROFILE_I2S_DONE()                        \
  do                                                    \
  {                                                     \
    g_audioProfile.i2sWriteUs += (micros() - _apI0);    \
    g_audioProfile.i2sWriteCalls++;                     \
  } while (0)

#else // 关闭时：全部展开为空语句

#define AUDIO_PROFILE_SD_BEGIN() ((void)0)
#define AUDIO_PROFILE_SD_LOCKED() ((void)0)
#define AUDIO_PROFILE_SD_IO_BEGIN() ((void)0)
#define AUDIO_PROFILE_SD_IO_DONE() ((void)0)
#define AUDIO_PROFILE_SD_BYTES(n) ((void)0)

#define AUDIO_PROFILE_FLAC_BEGIN() ((void)0)
#define AUDIO_PROFILE_FLAC_DONE() ((void)0)
#define AUDIO_PROFILE_FLAC_FRAME_OUT() ((void)0)
#define AUDIO_PROFILE_FLAC_BUDGET_EXIT() ((void)0)

#define AUDIO_PROFILE_I2S_BEGIN() ((void)0)
#define AUDIO_PROFILE_I2S_DONE() ((void)0)

inline void AudioProfile_Print(void) {}

#endif // ENABLE_AUDIO_PROFILE

#endif // AUDIOPROFILE_H
