/*
  AudioGeneratorOpus
  Audio output generator that plays Opus audio files
    
  Copyright (C) 2020  Earle F. Philhower, III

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

#include <AudioGeneratorOpus.h>
#include "AudioLoopBudget.h"

AudioGeneratorOpus::AudioGeneratorOpus()
{
  of = nullptr;
  buff = nullptr;
  buffPtr = 0;
  buffLen = 0;
  running = false;
}

AudioGeneratorOpus::~AudioGeneratorOpus()
{
  if (of) op_free(of);
  of = nullptr;
  free(buff);
  buff = nullptr;
}

#define OPUS_BUFF 1024

bool AudioGeneratorOpus::begin(AudioFileSource *source, AudioOutput *output)
{
  buff = (int16_t*)malloc(OPUS_BUFF * sizeof(int16_t));
  if (!buff) {
    log_e("malloc failed");
    return false;
  }

  if (!source) {
    log_e("source is null");
    return false;
  }
  file = source;
  if (!output) {
    log_e("output is null");
    return false;
  }
  this->output = output;
  if (!file->isOpen()) {
    log_e("file not open");
    return false; // Error
  }

  int err;
  of = op_open_callbacks((void*)this, &_cb, nullptr, 0, &err);
  if (!of) {
    log_e("op_open_callbacks failed, errno: %d", err);
    return false;
  }

  // Process tags immediately after opening the file
  processTags();

  prev_li = -1;
  lastSample[0] = 0;
  lastSample[1] = 0;

  buffPtr = 0;
  buffLen = 0;

  output->begin();

  // These are fixed by Opus
  output->SetRate(48000);
  output->SetBitsPerSample(16);
  output->SetChannels(2);

  running = true;
  return true;
}

bool AudioGeneratorOpus::loop()
{
  /* 刻意不带初值：本函数有多处 `goto done`，带初值的局部变量会编译不过 */
  uint32_t budgetStart;
  uint32_t sentSamples;

  if (!running) goto done;

  if (!output->ConsumeSample(lastSample)) goto done; // Try and send last buffered sample

  /* 【有界化】见 AudioLoopBudget.h：这条 do/while 在「I2S 写入一直不阻塞」
     时会永不退出，导致 UI 全部失灵 + core0 看门狗复位。 */
  budgetStart = millis();
  sentSamples = 0;

  do {
    if (buffPtr == buffLen) {
      int ret = op_read_stereo(of, (opus_int16 *)buff, OPUS_BUFF);
      if (ret == OP_HOLE) {
        // fprintf(stderr,"\nHole detected! Corrupt file segment?\n");
        continue;
      } else if (ret <= 0) {
        running = false;
        goto done;
      }
     buffPtr = 0;
     buffLen = ret * 2;
    }

    #ifdef CONFIG_DAC_32bit
    lastSample[AudioOutput::LEFTCHANNEL] = buff[buffPtr] << 16; 
    lastSample[AudioOutput::RIGHTCHANNEL] = buff[buffPtr+1] << 16; 
    #else
    lastSample[AudioOutput::LEFTCHANNEL] = buff[buffPtr] & 0xffff; 
    lastSample[AudioOutput::RIGHTCHANNEL] = buff[buffPtr+1] & 0xffff; 
    #endif
    buffPtr += 2;

    /* 到量 / 超时就返回，把控制权交还给 Music_Loop() */
    if ((++sentSamples >= AUDIO_LOOP_MAX_SAMPLES) ||
        ((millis() - budgetStart) >= AUDIO_LOOP_MAX_MS)) {
      break;
    }
  } while (running && output->ConsumeSample(lastSample));

done:
  file->loop();
  output->loop();

  return running;
}

bool AudioGeneratorOpus::stop()
{
  if (of) op_free(of);
  of = nullptr;
  free(buff);
  buff = nullptr;
  running = false;
  output->stop();
  return true;
}

bool AudioGeneratorOpus::isRunning()
{
  return running;
}

/* 原地跳转到指定毫秒位置。

   op_pcm_seek() 由 opusfile 完成「回溯到目标包 → 重建解码状态」，
   精确到采样点，比按字节估算可靠得多。

   ⚠ 必须清掉帧内缓冲与上一帧残留样本：它们属于跳转前的位置，
     不清的话跳转后头几毫秒会播出跳转前的尾巴（听感像爆音）。
   ⚠ prev_li 也要复位：链式 Opus 流（多段拼接）里它标记当前段号，
     跳转跨段后不复位会拿错段的 tags/信息。 */
bool AudioGeneratorOpus::seekToMs(uint32_t ms)
{
  if (of == nullptr || !running)
  {
    return false;
  }
  if (!op_seekable(of))
  {
    log_e("OPUS seek 失败: 流不可 seek");
    return false;
  }

  /* Opus 解码恒为 48kHz（见 processTags() 里算总时长那处），
     所以毫秒换算采样点固定用 48000。 */
  const ogg_int64_t pcm = (ogg_int64_t)(((uint64_t)ms * 48000ULL) / 1000ULL);
  if (op_pcm_seek(of, pcm) != 0)
  {
    log_e("OPUS seek 失败: ms=%u -> pcm=%lld", (unsigned)ms, (long long)pcm);
    return false;
  }

  buffPtr = 0;
  buffLen = 0;
  lastSample[0] = 0;
  lastSample[1] = 0;
  prev_li = -1;

  log_i("OPUS seek 成功: ms=%u -> pcm=%lld", (unsigned)ms, (long long)pcm);
  return true;
}

int AudioGeneratorOpus::read_cb(unsigned char *_ptr, int _nbytes) {
  if (_nbytes == 0) return 0;
  _nbytes = file->read(_ptr, _nbytes);
  if (_nbytes == 0) return -1;
  return _nbytes;
}

int AudioGeneratorOpus::seek_cb(opus_int64 _offset, int _whence) {
  if (!file->seek((int32_t)_offset, _whence)) return -1;
  return 0;
}

opus_int64 AudioGeneratorOpus::tell_cb() {
  return file->getPos();
}

int AudioGeneratorOpus::close_cb() {
  // NO OP, we close in main loop
  return 0;
}

void AudioGeneratorOpus::processTags()
{
  const OpusTags *tags = op_tags(of, -1); // -1 means current link
  if (!tags) {
    log_w("No tags found in Opus file");
    return;
  }

  // Log vendor string
  if (tags->vendor) {
    log_i("Opus Vendor: %s", tags->vendor);
  }

  // Process all user comments
  for (int i = 0; i < tags->comments; i++) {
    if (tags->user_comments[i] && tags->comment_lengths[i] > 0) {
      // Create a null-terminated copy for processing
      const unsigned MAX_STATIC = 255;
      char staticBuf[256];
      char *buf = nullptr;
      
      if (tags->comment_lengths[i] > MAX_STATIC) {
        // Try dynamic allocation
        buf = (char *)malloc(tags->comment_lengths[i] + 1);
        if (buf) {
          memcpy(buf, tags->user_comments[i], tags->comment_lengths[i]);
          buf[tags->comment_lengths[i]] = '\0';
        } else {
          // Allocation failed, fallback to static buffer and truncate
          memcpy(staticBuf, tags->user_comments[i], MAX_STATIC);
          staticBuf[MAX_STATIC] = '\0';
          buf = staticBuf;
        }
      } else {
        // Use static buffer
        memcpy(staticBuf, tags->user_comments[i], tags->comment_lengths[i]);
        staticBuf[tags->comment_lengths[i]] = '\0';
        buf = staticBuf;
      }
      
      // Find the first '=' separator
      char *eq = strchr(buf, '=');
      if (eq) {
        *eq = '\0'; // split into key and value
        const char *key = buf;
        const char *value = eq + 1;
        // log_i("Opus Tag: %s = %s", key, value);
        cb.md(key, false, value);
      } else {
        // No '=', treat whole string as key with empty value
        // log_i("Opus Tag: %s", buf);
        cb.md(buf, false, "");
      }
      
      // Free dynamic allocation if used
      if (buf != staticBuf && buf != nullptr) {
        free(buf);
      }
    }
  }
  
  // Calculate and send total time if possible
  ogg_int64_t total_samples = op_pcm_total(of, -1);
  if (total_samples > 0) {
    // Opus always decodes at 48000 Hz
    uint64_t total_time = (uint64_t)total_samples * 1000 / 48000;
    log_i("Total time: %llu ms", total_time);
    cb.md("tlen", false, ((String)total_time).c_str());
  }
}
