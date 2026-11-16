/*
  AudioLoopBudget —— 解码循环的「单次调用预算」

  【为什么必须有这个东西】

  解码任务（main.cpp 里 core0 的 audioTask）是 UI 命令
  （播放/暂停、上一首/下一首、音量、列表选曲）**唯一**的消费点，
  而它跑在 configMAX_PRIORITIES-1（最高优先级）上。
  只要某一次 s_generator->loop() 不返回，就会同时发生两件坏事：

    1) 界面上所有音频操作变成「按了没反应」，而且是永久的 ——
       命令没人消费，越点越积压；
    2) core0 的 IDLE 任务被彻底饿死 → Task Watchdog 触发 → 整机复位。

  实测就是这么炸的（FLAC、高码率文件，烧录后十几秒）：
      E task_wdt: - IDLE0 (CPU 0)
      E task_wdt: CPU 0: audioTask
      Backtrace: i2s_channel_write
                 <- AudioOutputI2S::ConsumeSample
                 <- AudioGeneratorFLAC::loop()   (第 405 行那条 do/while)
                 <- Music_Loop() <- audioTask

  根因是这一族稳态循环：
      do { ...产生一个样本... } while (running && output->ConsumeSample(lastSample));
  它**默认 I2S 写入迟早会阻塞**（DMA 满）从而自然退出。
  但只要解码速度跟不上 DMA 的消耗速度（高采样率 / 24bit / 高压缩比的花式文件
  很容易这样），i2s_channel_write 每次都立刻成功，ConsumeSample 永远返回 true，
  这个循环就再也不退出了。MP3 那条路以前踩过同样的坑（见它的 goto retry），
  当时只补了 MP3，FLAC/WAV/OGG/Opus 都还留着 —— 这次统一补上。

  【约定】
  每个 generator 的 loop() 必须保证单次调用有明确的 CPU 时间上限和样本数上限，
  到点就返回，把控制权交还给 Music_Loop()。
  提前 break 不会丢样本：那个已经算好、但还没 ConsumeSample 的样本，
  会在下一次进入 loop() 时由函数开头那次 ConsumeSample(lastSample) 补上。
*/

#ifndef AUDIOLOOPBUDGET_H
#define AUDIOLOOPBUDGET_H

#include <stdint.h>

// 单次 loop() 占用的 CPU 时间上限(ms)。到点必须返回。
#define AUDIO_LOOP_MAX_MS 20u

// 单次 loop() 最多推送的样本数（≈93ms 音频 @44.1kHz，远大于 DMA 的 2048 帧，
// 所以正常情况下这个上限根本不会触发 —— 它只在「I2S 永不阻塞」的病态情况下兜底）
#define AUDIO_LOOP_MAX_SAMPLES 4096u

#endif // AUDIOLOOPBUDGET_H
