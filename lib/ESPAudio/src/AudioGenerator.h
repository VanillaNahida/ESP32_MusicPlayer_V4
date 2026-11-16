/*
  AudioGenerator
  Base class of an audio output generator
  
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

#ifndef _AUDIOGENERATOR_H
#define _AUDIOGENERATOR_H

#include <Arduino.h>
#include "AudioStatus.h"
#include "AudioFileSource.h"
#include "AudioOutput.h"

class AudioGenerator
{
  public:
    AudioGenerator() { lastSample[0] = 0; lastSample[1] = 0; };
    virtual ~AudioGenerator() {};
    virtual bool begin(AudioFileSource *source, AudioOutput *output) { (void)source; (void)output; return false; };
    virtual bool loop() { return false; };
    virtual bool stop() { return false; };
    virtual bool isRunning() { return false;};
    virtual void desync () { };

    /* 原地跳转到曲目内的指定毫秒位置（不重开文件、不重开解码器）。

       默认不支持（返回 false）。支持的解码器各自实现：
         FLAC —— libFLAC seek_absolute()，精确到采样点
         OGG  —— Tremor ov_time_seek()，库内部二分定位 + 解码到目标
         OPUS —— opusfile op_pcm_seek()，精确到采样点
         M4A  —— 容器里已有 sampleTable 帧索引，直接换帧下标

       为什么必须是「原地」跳转而不是把文件指针挪到中间再重开解码器：
       对 Ogg/MP4 这类容器，begin() 必须从文件头解析（Ogg 页结构、moov 原子
       都在开头），跳进中间再重开会直接失败、整首歌没声。详见 Music.cpp 里
       seek 分支的说明。

       调用方约定：只有返回 true 才认为跳转成功，此时可以从 loop() 继续解码；
       返回 false 时调用方自行决定兜底策略（当前是忽略本次拖动）。 */
    virtual bool seekToMs(uint32_t ms) { (void)ms; return false; };

  public:
    virtual bool RegisterMetadataCB(AudioStatus::metadataCBFn fn, void *data) { return cb.RegisterMetadataCB(fn, data); }
    virtual bool RegisterStatusCB(AudioStatus::statusCBFn fn, void *data) { return cb.RegisterStatusCB(fn, data); }

  protected:
    bool running;
    AudioFileSource *file;
    AudioOutput *output;
    #ifdef CONFIG_DAC_32bit
    int32_t lastSample[2];
    #else
    int16_t lastSample[2];
    #endif

  protected:
    AudioStatus cb;
};

struct XingHeaderInfo {
    bool valid = false;         // 是否成功解析
    uint32_t frames = 0;       // 总帧数
    uint32_t bytes = 0;        // 音频数据总字节数（可能为0，表示未存储）
    uint32_t bitrate = 0;      // 平均比特率 (bps)
    float duration = 0.0f;     // 总时长 (秒)
    int sampleRate = 0;        // 采样率
    int channels = 0;          // 声道数（从帧头获取）
};

extern XingHeaderInfo parseXingHeader(const uint8_t* buf, size_t len);

#endif
