/*
  AudioGeneratorFLAC
  Audio output generator that plays FLAC audio files

  Copyright (C) 2017  Earle F. Philhower, III

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <AudioGeneratorFLAC.h>
#include "AlbumArtStore.h"
#include "AudioLoopBudget.h"
#include "AudioProfile.h"
#include <stdlib.h>

AudioGeneratorFLAC::AudioGeneratorFLAC()
{
  flac = NULL;
  channels = 0;
  sampleRate = 0;
  bitsPerSample = 0;
  buff[0] = NULL;
  buff[1] = NULL;
  buffPtr = 0;
  buffLen = 0;
  running = false;
  // Initialize timing statistics (if enabled)
#if ENABLE_FLAC_DECODE_TIMING
  decodeTimeSumUs = 0;
  decodeCount = 0;
  lastLogMs = 0;
#endif
}

AudioGeneratorFLAC::~AudioGeneratorFLAC()
{
  if (flac)
    FLAC__stream_decoder_delete(flac);
  flac = NULL;
}

bool AudioGeneratorFLAC::begin(AudioFileSource *source, AudioOutput *output)
{
  if (!source)
    return false;
  file = source;
  if (!output)
    return false;
  this->output = output;
  if (!file->isOpen())
    return false; // Error
  if (en_ringbuff)
  {
    start_fillTask();
  }

  flac = FLAC__stream_decoder_new();
  if (!flac)
    return false;

  (void)FLAC__stream_decoder_set_md5_checking(flac, false);
  /* 只请求需要的元数据块。
     ⚠ PICTURE 必须在这里显式请求，否则 libFLAC 会**跳过**封面块、
       metadata_cb 根本不会被调用 —— 这正是以前「FLAC 封面读不出来」的第一个原因。
       以前故意不请求它是担心占内存，但封面本来就该显示：体积由
       AlbumArtStore 的 1MB 上限兜底，超限会明确打日志，而不是静默没有封面。 */
  FLAC__stream_decoder_set_metadata_respond(flac, FLAC__METADATA_TYPE_STREAMINFO);
  FLAC__stream_decoder_set_metadata_respond(flac, FLAC__METADATA_TYPE_SEEKTABLE);
  FLAC__stream_decoder_set_metadata_respond(flac, FLAC__METADATA_TYPE_VORBIS_COMMENT);
  FLAC__stream_decoder_set_metadata_respond(flac, FLAC__METADATA_TYPE_PICTURE);
  // FLAC__stream_decoder_set_metadata_respond_all(flac);

  FLAC__StreamDecoderInitStatus ret = FLAC__stream_decoder_init_stream(
      flac,
      _read_cb,
      _seek_cb,
      _tell_cb,
      _length_cb,
      _eof_cb,
      _write_cb,
      _metadata_cb,
      _error_cb,
      reinterpret_cast<void *>(this));
  if (ret != FLAC__STREAM_DECODER_INIT_STATUS_OK)
  {
    FLAC__stream_decoder_delete(flac);
    flac = NULL;
    return false;
  }
  // Process metadata immediately so that callbacks (e.g., Vorbis comments) are invoked before audio playback starts
  FLAC__stream_decoder_process_until_end_of_metadata(flac);

  output->begin();
  running = true;
  lastSample[0] = 0;
  lastSample[1] = 0;
  channels = 0;
  return true;
}

bool AudioGeneratorFLAC::loop()
{
  FLAC__bool ret;

  /* 这两个变量刻意**不带初值**声明在函数最上方：
     本函数里有多处 `goto done`，带初值的局部变量会被判为「跳过初始化」而编译不过。
     真正的赋值在下面解码循环开始之前。 */
  uint32_t budgetStart;
  uint32_t sentSamples;

  if (!running)
    goto done;

  if (channels && !output->ConsumeSample(lastSample))
    goto done; // Try and send last buffered sample

  /* 【有界化】见 AudioLoopBudget.h。
     下面这条 do/while 默认「I2S 写入迟早会阻塞」从而自然退出，
     但只要 FLAC 解码速度跟不上 DMA 的消耗速度（高采样率 / 24bit 文件
     很容易这样），ConsumeSample 就会一直返回 true，循环永不退出 ——
     于是 UI 全部失灵 + 看门狗复位（这就是实测崩在 405 行的原因）。
     加了预算之后：单次调用最多占 AUDIO_LOOP_MAX_MS 毫秒 / 推 AUDIO_LOOP_MAX_SAMPLES 个样本。
     提前 break 不丢样本：那个算好但还没送出的样本会在下一次进入本函数时
     由上面那句 ConsumeSample(lastSample) 补上。 */
  budgetStart = millis();
  sentSamples = 0;

  do
  {
    if (buffPtr == buffLen)
    {
      /* 解码计时有两个独立的开关：
         · ENABLE_FLAC_DECODE_TIMING —— 每 5 秒打一条「平均解码耗时」日志（老功能，保留）
         · ENABLE_AUDIO_PROFILE       —— 累加到 g_audioProfile，由主循环每秒汇总（新埋点）
         两者都在时不要各测一次 micros()，共用同一次计时。 */
#if ENABLE_FLAC_DECODE_TIMING
      uint64_t startUs = micros();
      AUDIO_PROFILE_FLAC_BEGIN();
      ret = FLAC__stream_decoder_process_single(flac);
      AUDIO_PROFILE_FLAC_DONE();
      uint64_t elapsedUs = micros() - startUs;
      decodeTimeSumUs += elapsedUs;
      decodeCount++;
      uint32_t nowMs = millis();
      if (nowMs - lastLogMs >= 5000 && decodeCount > 0)
      {
        uint64_t avgUs = decodeTimeSumUs / decodeCount;
        log_i("Avg FLAC decode time: %llu us over %u calls", avgUs, decodeCount);
        decodeTimeSumUs = 0;
        decodeCount = 0;
        lastLogMs = nowMs;
      }
#elif ENABLE_AUDIO_PROFILE
      AUDIO_PROFILE_FLAC_BEGIN();
      ret = FLAC__stream_decoder_process_single(flac);
      AUDIO_PROFILE_FLAC_DONE();
#else
      ret = FLAC__stream_decoder_process_single(flac);
#endif
      if (!ret)
      {
        FLAC__StreamDecoderState state = FLAC__stream_decoder_get_state(flac);
        if (state == FLAC__STREAM_DECODER_END_OF_STREAM)
        {
          log_i("FLAC stream ended normally.");
        }
        else
        {
          log_e("FLAC fatal error, decoder state: %s", FLAC__StreamDecoderStateString[state]);
        }
        running = false;
        goto done;
      }
      else
      {
        // We might be done...
        if (FLAC__stream_decoder_get_state(flac) == FLAC__STREAM_DECODER_END_OF_STREAM)
        {
          running = false;
          goto done;
        }
        unsigned newsr = FLAC__stream_decoder_get_sample_rate(flac);
        unsigned newch = FLAC__stream_decoder_get_channels(flac);
        unsigned newbps = FLAC__stream_decoder_get_bits_per_sample(flac);
        if (newsr != sampleRate)
          output->SetRate(sampleRate = newsr);
        if (newch != channels)
          output->SetChannels(channels = newch);
        if (newbps != bitsPerSample)
          output->SetBitsPerSample(bitsPerSample = newbps);
      }
    }

    // Check for some weird case where above didn't give any data
    if (buffPtr == buffLen)
    {
      goto done; // At some point the flac better error and we'll return
    }
#ifdef CONFIG_DAC_32bit
    int shift = 0;
    if (bitsPerSample <= 8)
      shift = 24;
    else if (bitsPerSample <= 16)
      shift = 16;
    else if (bitsPerSample <= 24)
      shift = 8;
    else
      shift = 0;

    // 多声道混合处理，将多声道混合为立体声输出
    if (channels == 1)
    {
      // 单声道，复制到两个声道
      int32_t sample = buff[0][buffPtr] << shift;
      lastSample[AudioOutput::LEFTCHANNEL] = sample;
      lastSample[AudioOutput::RIGHTCHANNEL] = sample;
    }
    else if (channels == 2)
    {
      // 立体声，直接输出
      lastSample[AudioOutput::LEFTCHANNEL] = buff[0][buffPtr] << shift;
      lastSample[AudioOutput::RIGHTCHANNEL] = buff[1][buffPtr] << shift;
    }
    else
    {
      // 多声道（3个或更多），进行混合处理
      int64_t left = 0, right = 0;

      // 简单的声道混合策略（可以根据需要调整）：
      // 假设声道顺序为：Front Left, Front Right, Center, LFE, Back Left, Back Right, ...
      // 这是一种简化的混合策略，实际应用中可能需要更复杂的处理

      // 将所有声道混合到立体声输出
      for (int ch = 0; ch < channels; ch++)
      {
        int32_t sample = ((const int32_t *)buff[ch])[buffPtr] << shift;
        // 简单的混合策略：将所有声道平均分配到左右声道
        if (ch % 2 == 0)
        {
          left += sample;
        }
        else
        {
          right += sample;
        }
      }

      // 如果声道数为奇数，将最后一个声道同时添加到左右声道
      if (channels % 2 == 1)
      {
        int32_t sample = ((const int32_t *)buff[channels - 1])[buffPtr] << shift;
        left += sample / 2;
        right += sample / 2;
      }

      // 平均化并防止溢出
      left /= channels;
      right /= channels;

      lastSample[AudioOutput::LEFTCHANNEL] = (int32_t)left;
      lastSample[AudioOutput::RIGHTCHANNEL] = (int32_t)right;
    }
#else
    if (bitsPerSample <= 16)
    {
      // 多声道混合处理，将多声道混合为立体声输出
      if (channels == 1)
      {
        // 单声道，复制到两个声道
        int16_t sample = buff[0][buffPtr] & 0xffff;
        lastSample[AudioOutput::LEFTCHANNEL] = sample;
        lastSample[AudioOutput::RIGHTCHANNEL] = sample;
      }
      else if (channels == 2)
      {
        // 立体声，直接输出
        lastSample[AudioOutput::LEFTCHANNEL] = buff[0][buffPtr] & 0xffff;
        lastSample[AudioOutput::RIGHTCHANNEL] = buff[1][buffPtr] & 0xffff;
      }
      else
      {
        // 多声道（3个或更多），进行混合处理
        int32_t left = 0, right = 0;

        // 简单的声道混合策略
        for (int ch = 0; ch < channels; ch++)
        {
          int16_t sample = ((const int16_t *)buff[ch])[buffPtr] & 0xffff;
          // 简单的混合策略：将所有声道平均分配到左右声道
          if (ch % 2 == 0)
          {
            left += sample;
          }
          else
          {
            right += sample;
          }
        }

        // 如果声道数为奇数，将最后一个声道同时添加到左右声道
        if (channels % 2 == 1)
        {
          int16_t sample = ((const int16_t *)buff[channels - 1])[buffPtr] & 0xffff;
          left += sample / 2;
          right += sample / 2;
        }

        // 平均化并防止溢出
        left /= channels;
        right /= channels;

        lastSample[AudioOutput::LEFTCHANNEL] = (int16_t)left;
        lastSample[AudioOutput::RIGHTCHANNEL] = (int16_t)right;
      }
    }
    else if (bitsPerSample <= 24)
    {
      // 多声道混合处理，将多声道混合为立体声输出
      if (channels == 1)
      {
        // 单声道，复制到两个声道
        int16_t sample = (buff[0][buffPtr] >> 8) & 0xffff;
        lastSample[AudioOutput::LEFTCHANNEL] = sample;
        lastSample[AudioOutput::RIGHTCHANNEL] = sample;
      }
      else if (channels == 2)
      {
        // 立体声，直接输出
        lastSample[AudioOutput::LEFTCHANNEL] = (buff[0][buffPtr] >> 8) & 0xffff;
        lastSample[AudioOutput::RIGHTCHANNEL] = (buff[1][buffPtr] >> 8) & 0xffff;
      }
      else
      {
        // 多声道（3个或更多），进行混合处理
        int32_t left = 0, right = 0;

        // 简单的声道混合策略
        for (int ch = 0; ch < channels; ch++)
        {
          int16_t sample = ((const int16_t *)buff[ch])[buffPtr] >> 8 & 0xffff;
          // 简单的混合策略：将所有声道平均分配到左右声道
          if (ch % 2 == 0)
          {
            left += sample;
          }
          else
          {
            right += sample;
          }
        }

        // 如果声道数为奇数，将最后一个声道同时添加到左右声道
        if (channels % 2 == 1)
        {
          int16_t sample = ((const int16_t *)buff[channels - 1])[buffPtr] >> 8 & 0xffff;
          left += sample / 2;
          right += sample / 2;
        }

        // 平均化并防止溢出
        left /= channels;
        right /= channels;

        lastSample[AudioOutput::LEFTCHANNEL] = (int16_t)left;
        lastSample[AudioOutput::RIGHTCHANNEL] = (int16_t)right;
      }
    }
    else
    {
      // 多声道混合处理，将多声道混合为立体声输出
      if (channels == 1)
      {
        // 单声道，复制到两个声道
        int16_t sample = (buff[0][buffPtr] >> 16) & 0xffff;
        lastSample[AudioOutput::LEFTCHANNEL] = sample;
        lastSample[AudioOutput::RIGHTCHANNEL] = sample;
      }
      else if (channels == 2)
      {
        // 立体声，直接输出
        lastSample[AudioOutput::LEFTCHANNEL] = (buff[0][buffPtr] >> 16) & 0xffff;
        lastSample[AudioOutput::RIGHTCHANNEL] = (buff[1][buffPtr] >> 16) & 0xffff;
      }
      else
      {
        // 多声道（3个或更多），进行混合处理
        int32_t left = 0, right = 0;

        // 简单的声道混合策略
        for (int ch = 0; ch < channels; ch++)
        {
          int16_t sample = ((const int16_t *)buff[ch])[buffPtr] >> 16 & 0xffff;
          // 简单的混合策略：将所有声道平均分配到左右声道
          if (ch % 2 == 0)
          {
            left += sample;
          }
          else
          {
            right += sample;
          }
        }

        // 如果声道数为奇数，将最后一个声道同时添加到左右声道
        if (channels % 2 == 1)
        {
          int16_t sample = ((const int16_t *)buff[channels - 1])[buffPtr] >> 16 & 0xffff;
          left += sample / 2;
          right += sample / 2;
        }

        // 平均化并防止溢出
        left /= channels;
        right /= channels;

        lastSample[AudioOutput::LEFTCHANNEL] = (int16_t)left;
        lastSample[AudioOutput::RIGHTCHANNEL] = (int16_t)right;
      }
    }
#endif
    buffPtr++;
    AUDIO_PROFILE_FLAC_FRAME_OUT(); // 埋点：这一帧已算好，即将推给输出

    /* 到量 / 超时就退出本轮，把控制权交还给 Music_Loop()（它还要收 UI 命令，
       而且必须定期让出 CPU，否则 core0 的 IDLE 任务被饿死会触发看门狗复位）。 */
    if ((++sentSamples >= AUDIO_LOOP_MAX_SAMPLES) ||
        ((millis() - budgetStart) >= AUDIO_LOOP_MAX_MS))
    {
      /* 埋点：因预算提前退出。非 0 说明「解码/输出跟不上，被预算强行打断」，
         是判断解码是否为瓶颈的直接证据。 */
      AUDIO_PROFILE_FLAC_BUDGET_EXIT();
      break;
    }
  } while (running && output->ConsumeSample(lastSample));

done:
  file->loop();
  output->loop();

  return running;
}

bool AudioGeneratorFLAC::stop()
{
  if (flac)
    FLAC__stream_decoder_delete(flac);
  flac = NULL;
  if (en_ringbuff)
  {
    if (ringBuf)
    {
      vRingbufferDelete(ringBuf);
      ringBuf = NULL;
    }
    if (ringBufferStorage)
    {
      heap_caps_free(ringBufferStorage);
      ringBufferStorage = NULL;
    }
    if (tempBuffer)
    {
      heap_caps_free(tempBuffer);
      tempBuffer = NULL;
    }
    // 1. 设置停止标志，让 fillTask 主动退出
    fillStopFlag = true;

    // 2. 等待 fillTask 完全退出（最多等待 2 秒）
    uint32_t waitMs = 0;
    while (filltaskhandle != NULL && waitMs < 2000)
    {
      vTaskDelay(10 / portTICK_PERIOD_MS);
      waitMs += 10;
    }
    if (filltaskhandle != NULL)
    {
      log_w("fillTask 未响应，强制删除");
      vTaskDelete(filltaskhandle);
      filltaskhandle = NULL;
    }
  }
  running = false;
  output->stop();
  return true;
}

bool AudioGeneratorFLAC::isRunning()
{
  return running;
}

/* 跳到指定样本位置。见头文件里 seekToSample 的说明。

   为什么用 libFLAC 的 seek_absolute 而不是自己 seek 文件指针：
   自己把文件指针挪到某个字节再重建解码器，会落在一个**帧的中间**，
   libFLAC 找不到同步码，process_single 直接返回 false，
   loop() 那边把它当成「解码失败 / 流结束」→ running = false。
   用户看到的就是「跳转后从头开始放」或者「跳完就不动了」。
   seek_absolute() 则是由 libFLAC 自己完成「定位 + 对齐帧边界 + 重建状态」，
   既精确又不会出现上面那种情况。

   ⚠ 必须同时清掉帧内缓冲（buffPtr/buffLen）与上一帧残留样本（lastSample），
     否则跳转后头几毫秒会播出**跳转前那一帧**的尾巴，听感上像爆音。 */
bool AudioGeneratorFLAC::seekToSample(uint64_t sample)
{
  if (flac == NULL || !running)
  {
    return false;
  }

  // 丢弃帧内残留：这些样本属于跳转前的位置
  buffPtr = 0;
  buffLen = 0;
  lastSample[0] = 0;
  lastSample[1] = 0;

  if (!FLAC__stream_decoder_seek_absolute(flac, sample))
  {
    log_e("FLAC seek 失败: sample=%llu", (unsigned long long)sample);
    return false;
  }

  log_i("FLAC seek 成功: sample=%llu", (unsigned long long)sample);
  return true;
}

/* 按毫秒跳转：换算成采样点后交给 seekToSample()。

   采样率优先取解码器自己解析到的 STREAMINFO（sampleRate），
   万一还没解出来就退回输出对象上记的值 —— 两者都拿不到才放弃。 */
bool AudioGeneratorFLAC::seekToMs(uint32_t ms)
{
  uint32_t rate = sampleRate;
  if (rate == 0 && output != nullptr)
  {
    rate = output->GetRate();
  }
  if (rate == 0)
  {
    return false;
  }

  const uint64_t sample = ((uint64_t)ms * (uint64_t)rate) / 1000ULL;
  return seekToSample(sample);
}

void AudioGeneratorFLAC::fillTask(void *param)
{
  AudioGeneratorFLAC *self = reinterpret_cast<AudioGeneratorFLAC *>(param);
  uint8_t try_count = 0;
  while (1)
  {
    if (self->fillStopFlag)
      break;
    // 从文件源读取一块数据
    if (self->tempBuffer == NULL)
    {
      break;
    }
    uint32_t bytesRead = self->file->read(self->tempBuffer, sizeof(uint8_t[TEMPBUF_SIZE]));
    if (bytesRead == 0)
    {
      break;
    }

  try_RingbufferSend:

    if (self->ringBuf == NULL)
    {
      break;
    }
    BaseType_t ret = xRingbufferSend(self->ringBuf, self->tempBuffer, bytesRead, 1000);
    if (ret != pdTRUE && !self->fillStopFlag)
    {
      try_count++;
      if (try_count > 3)
        goto try_RingbufferSend;
      else
      {
        log_w("环形缓冲区满，等待重试");
        self->file->seek(self->file->getPos() - bytesRead, 0); // 回退文件指针
        try_count = 0;
        vTaskDelay(5 / portTICK_PERIOD_MS);
        continue;
      }
    }
  }
  log_i("后台缓冲区填充任务终止, 当前最小剩余栈:%ld", uxTaskGetStackHighWaterMark(NULL));
  self->filltaskhandle = NULL;
  vTaskDelete(NULL);
}

void AudioGeneratorFLAC::start_fillTask()
{
  log_i("初始化环形缓冲区");
  size_t RINGBUF = RINGBUF_SIZE;
  ringBufferStorage = (uint8_t *)heap_caps_malloc(RINGBUF, MALLOC_CAP_SPIRAM);
  if (!ringBufferStorage)
  {
    RINGBUF = RINGBUF_SIZE / 2;
    ringBufferStorage = (uint8_t *)heap_caps_malloc(RINGBUF, MALLOC_CAP_SPIRAM);
    if (!ringBufferStorage)
    {
      log_e("Failed to allocate PSRAM for ring buffer");
      en_ringbuff = false;
      return;
    }
  }

  tempBuffer = (uint8_t *)heap_caps_malloc(TEMPBUF_SIZE, MALLOC_CAP_SPIRAM);
  if (!tempBuffer)
  {
    log_e("Failed to allocate PSRAM for tempBuffer");
    heap_caps_free(ringBufferStorage);
    en_ringbuff = false;
    return;
  }

  ringBuf = xRingbufferCreateStatic(RINGBUF, RINGBUF_TYPE_BYTEBUF, ringBufferStorage, &StaticRingbuffer);
  if (!ringBuf)
  {
    heap_caps_free(ringBufferStorage);
    heap_caps_free(tempBuffer);
    en_ringbuff = false;
    return;
  }
  // BaseType_t core = xPortGetCoreID();
  // if (core == 0)
  //   core = 1;
  // else
  //   core = 0;
  xTaskCreatePinnedToCore(&fillTask, "fillTsak", 2560, this, 4, &filltaskhandle, 1);
  delay(100);
}

FLAC__StreamDecoderReadStatus AudioGeneratorFLAC::read_cb(const FLAC__StreamDecoder *decoder, FLAC__byte buffer[], size_t *bytes)
{
  (void)decoder;
  if (*bytes == 0)
    return FLAC__STREAM_DECODER_READ_STATUS_ABORT;
  if (en_ringbuff)
  {
    size_t requested = *bytes;
    size_t received = 0;

    // 从 Ringbuffer 接收数据（非阻塞，有数据则返回，无数据则返回0）
    uint8_t *data = (uint8_t *)xRingbufferReceiveUpTo(ringBuf, &received, 0, requested);
    if (data != NULL && received > 0)
    {
      memcpy(buffer, data, received);
      vRingbufferReturnItem(ringBuf, (void *)data); // 释放已读数据
      *bytes = received;
      return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
    }
  }
  else
  {
    *bytes = file->read(buffer, sizeof(FLAC__byte) * (*bytes));
  }
  if (*bytes == 0 && (file->getPos() >= file->getSize()))
    return FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM;
  return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
}
FLAC__StreamDecoderSeekStatus AudioGeneratorFLAC::seek_cb(const FLAC__StreamDecoder *decoder, FLAC__uint64 absolute_byte_offset)
{
  (void)decoder;
  if (en_ringbuff)
  {
    size_t received;
    uint8_t *data;
    // 持续接收直到缓冲区为空
    while ((data = (uint8_t *)xRingbufferReceiveUpTo(ringBuf, &received, 0, SIZE_MAX)) != NULL)
    {
      vRingbufferReturnItem(ringBuf, data);
    }
  }
  if (!file->seek((int32_t)absolute_byte_offset, 0))
    return FLAC__STREAM_DECODER_SEEK_STATUS_ERROR;
  return FLAC__STREAM_DECODER_SEEK_STATUS_OK;
}
FLAC__StreamDecoderTellStatus AudioGeneratorFLAC::tell_cb(const FLAC__StreamDecoder *decoder, FLAC__uint64 *absolute_byte_offset)
{
  (void)decoder;
  if (en_ringbuff)
  {
    // 获取文件的实际物理位置
    uint32_t filePos = file->getPos();

    // 获取 Ringbuffer 中尚未被读取的数据量
    size_t bufferedBytes = 0;
    vRingbufferGetInfo(ringBuf, NULL, NULL, NULL, NULL, &bufferedBytes);

    // 流当前位置 = 文件位置 - 缓冲区内未读字节数
    if (filePos >= bufferedBytes)
    {
      *absolute_byte_offset = filePos - bufferedBytes;
    }
    else
    {
      *absolute_byte_offset = 0; // 防御性处理
    }
  }
  else
  {
    *absolute_byte_offset = file->getPos();
  }
  return FLAC__STREAM_DECODER_TELL_STATUS_OK;
}

FLAC__StreamDecoderLengthStatus AudioGeneratorFLAC::length_cb(const FLAC__StreamDecoder *decoder, FLAC__uint64 *stream_length)
{
  (void)decoder;
  *stream_length = file->getSize();
  return FLAC__STREAM_DECODER_LENGTH_STATUS_OK;
}
FLAC__bool AudioGeneratorFLAC::eof_cb(const FLAC__StreamDecoder *decoder)
{
  (void)decoder;
  if (en_ringbuff)
  {
    size_t bufferedBytes;
    vRingbufferGetInfo(ringBuf, NULL, NULL, NULL, NULL, &bufferedBytes);
    if ((file->getPos() >= file->getSize()) && bufferedBytes == 0)
      return true;
  }
  else
  {
    if (file->getPos() >= file->getSize())
      return true;
  }
  return false;
}
FLAC__StreamDecoderWriteStatus AudioGeneratorFLAC::write_cb(const FLAC__StreamDecoder *decoder, const FLAC__Frame *frame, const FLAC__int32 *const buffer[])
{
  (void)decoder;
  // Hackish warning here.  FLAC sends the buffer but doesn't free it until the next call to decode_frame, so we stash
  // the pointers here and use it in our loop() instead of memcpy()'ing into yet another buffer.
  buffLen = frame->header.blocksize;

  // 支持最多8个声道（FLAC__MAX_CHANNELS）
  for (int i = 0; i < frame->header.channels && i < 8; i++)
  {
    buff[i] = (const int *)buffer[i];
  }

  // 如果声道数少于2个，复制第一个声道到第二个缓冲区
  if (frame->header.channels < 2)
  {
    buff[1] = (const int *)buffer[0];
  }

  buffPtr = 0;
  return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}
void AudioGeneratorFLAC::metadata_cb(const FLAC__StreamDecoder *decoder, const FLAC__StreamMetadata *metadata)
{
  (void)decoder;
  (void)metadata;

  switch (metadata->type)
  {
  case FLAC__METADATA_TYPE_STREAMINFO:
    // 处理流信息（采样率、声道数等）
    log_i("FLAC StreamInfo: %lu Hz, %u bits, %u channels, %llu samples",
          metadata->data.stream_info.sample_rate,
          metadata->data.stream_info.bits_per_sample,
          metadata->data.stream_info.channels,
          metadata->data.stream_info.total_samples);
    if (metadata->data.stream_info.sample_rate != 0 && metadata->data.stream_info.total_samples != 0)
    {
      uint64_t total_time = metadata->data.stream_info.total_samples * 1000 / metadata->data.stream_info.sample_rate;
      log_i("tatal time: %llu", total_time);
      cb.md("tlen", false, ((String)total_time).c_str());
    }

    break;
  case FLAC__METADATA_TYPE_VORBIS_COMMENT:
    // 处理 Vorbis 注释（标签信息）
    log_i("FLAC Vorbis Comments: %u comments",
          metadata->data.vorbis_comment.num_comments);
    // If a user‑provided metadata callback is registered, forward each comment
    for (unsigned i = 0; i < metadata->data.vorbis_comment.num_comments; ++i)
    {
      const FLAC__StreamMetadata_VorbisComment_Entry *entry = &metadata->data.vorbis_comment.comments[i];
      // The entry is a "KEY=VALUE" UTF‑8 string (not null‑terminated, length given)
      // Allocate memory if the entry length exceeds 255 bytes.
      const unsigned MAX_STATIC = 255; // max length for static buffer (excluding null)
      char staticBuf[256];
      char *buf = nullptr;
      unsigned copyLen = 0;
      if (entry->length > MAX_STATIC)
      {
        // Try dynamic allocation
        buf = (char *)malloc(entry->length + 1);
        if (buf)
        {
          memcpy(buf, entry->entry, entry->length);
          buf[entry->length] = '\0';
          copyLen = entry->length;
        }
        else
        {
          // Allocation failed, fallback to static buffer and truncate
          copyLen = MAX_STATIC;
          memcpy(staticBuf, entry->entry, copyLen);
          staticBuf[copyLen] = '\0';
          buf = staticBuf;
        }
      }
      else
      {
        // Use static buffer
        copyLen = entry->length;
        memcpy(staticBuf, entry->entry, copyLen);
        staticBuf[copyLen] = '\0';
        buf = staticBuf;
      }
      // Find the first '=' separator
      char *eq = strchr(buf, '=');
      if (eq)
      {
        *eq = '\0'; // split into key and value
        const char *key = buf;
        const char *value = eq + 1;
        cb.md(key, false, value);
      }
      else
      {
        // No '=', treat whole string as type with empty value
        cb.md(buf, false, "");
      }
      // Free dynamic allocation if used
      if (buf != staticBuf && buf != nullptr)
      {
        free(buf);
      }
    }
    break;

  case FLAC__METADATA_TYPE_PICTURE:
  {
    /* 处理专辑封面。

       FLAC 的封面存在 PICTURE 元数据块里，和 MP3 的 ID3 APIC 帧完全是两回事。
       以前这里只打了一条 log_i 就结束，封面从来没进过存储，
       所以 FLAC 永远显示默认封面（而 MP3 一直正常）。

       现在把它交给 AlbumArtStore —— 也就是 UI 那边 Music_GetAlbumCover()
       读的同一份存储；store() 会让 revision 自增，UI 据此触发后台解码。 */
    const FLAC__StreamMetadata_Picture *pic = &metadata->data.picture;

    // mime_type 为 "-->" 表示「图片在外部的 URL」，data 里只是一段链接文本，跳过
    if (pic->mime_type != nullptr && strncmp(pic->mime_type, "-->", 3) == 0)
    {
      log_i("FLAC Picture 是外部链接，跳过: %s", pic->mime_type);
      break;
    }

    /* 优先用「正面封面」。一首 FLAC 可以塞多张图（背面、艺人照、CD 盘面…），
       而且元数据块的排列顺序没有保证，所以不能简单地让「最后一张覆盖前面」。
       策略：正面封面永远接受；其它类型只在当前还没有封面时才收。 */
    const bool isFront = (pic->type == FLAC__STREAM_METADATA_PICTURE_TYPE_FRONT_COVER);
    if (!isFront && AlbumArtStore::data() != nullptr)
    {
      log_i("FLAC Picture: 已有封面，跳过非正面图 (type=%u)", (unsigned)pic->type);
      break;
    }

    if (AlbumArtStore::store(pic->data, pic->data_length))
    {
      Serial.printf("[FLAC] 封面已读取: %ux%u, %u 字节, %s\n",
                    (unsigned)pic->width, (unsigned)pic->height,
                    (unsigned)pic->data_length,
                    isFront ? "正面封面" : "非正面图");
    }
    else
    {
      Serial.printf("[FLAC] 封面未能存入: %u 字节 (mime=%s)\n",
                    (unsigned)pic->data_length,
                    (pic->mime_type != nullptr) ? pic->mime_type : "?");
    }
    break;
  }
  default:
    // 其他类型的元数据
    log_i("FLAC Metadata type: %d", metadata->type);
    break;
  }
}
void AudioGeneratorFLAC::error_cb(const FLAC__StreamDecoder *decoder, FLAC__StreamDecoderErrorStatus status)
{
  (void)decoder;
  log_e("%s", FLAC__StreamDecoderErrorStatusString[status]);
}
