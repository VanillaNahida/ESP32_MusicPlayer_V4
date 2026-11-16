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

#ifndef _AUDIOGENERATORFLAC_H
#define _AUDIOGENERATORFLAC_H

#include <AudioGenerator.h>
extern "C"
{
#include "libflac/FLAC/stream_decoder.h"
#include <freertos/ringbuf.h>
};

#define RINGBUF_SIZE (1024 * 1024) // 1 MB
#define TEMPBUF_SIZE (16 * 1024)

// Macro to control decode timing logging. Define ENABLE_FLAC_DECODE_TIMING to 0 to disable.
// Users can override this definition via compiler flags or before including this header.

class AudioGeneratorFLAC : public AudioGenerator
{
public:
  AudioGeneratorFLAC();
  virtual ~AudioGeneratorFLAC() override;
  virtual bool begin(AudioFileSource *source, AudioOutput *output) override;
  virtual bool loop() override;
  virtual bool stop() override;
  virtual bool isRunning() override;
  void _en_ringbuff(bool en) { en_ringbuff = en; };

  /* 跳到指定的样本位置（精确到采样点，不是估算）。

     为什么 FLAC 可以做到精确跳转而 MP3 不行：
     libFLAC 自带 FLAC__stream_decoder_seek_absolute()，它会
       1) 查 SEEKTABLE（本解码器已用 set_metadata_respond 请求了）
          或退化为从头顺序扫描；
       2) 自行对齐到帧边界；
       3) 重建解码器状态。
     所以这里不需要「按字节估算位置」那种碰运气的做法，
     也不会出现「跳过去找不到帧头 → 直接判定播放结束」的问题。
     这正是之前用 startByte 硬跳进文件中间会失败的原因。

     返回 true 表示跳转成功（此时可以从 loop() 继续解码）。 */
  bool seekToSample(uint64_t sample);

  /* 按毫秒跳转（AudioGenerator 的统一 seek 接口）。
     内部换算成采样点后走上面的 seekToSample()，精度不变。 */
  virtual bool seekToMs(uint32_t ms) override;

protected:
  // FLAC info
  uint16_t channels;
  uint16_t bitsPerSample;
  uint32_t sampleRate;

  // We need to buffer some data in-RAM to avoid doing 1000s of small reads
  // 支持最多8个声道（FLAC__MAX_CHANNELS）
  const int *buff[8];
  uint16_t buffPtr;
  uint16_t buffLen;
  FLAC__StreamDecoder *flac;
  // Timing statistics for decoder processing (enabled when ENABLE_FLAC_DECODE_TIMING != 0)
#if ENABLE_FLAC_DECODE_TIMING
  uint64_t decodeTimeSumUs = 0; // Sum of decode times in microseconds
  uint32_t decodeCount = 0;     // Number of decode calls measured
  uint32_t lastLogMs = 0;       // Last time average was logged (milliseconds)
#endif

  static void fillTask(void *param);
  void start_fillTask();
  TaskHandle_t filltaskhandle = NULL;
  RingbufHandle_t ringBuf = NULL;
  StaticRingbuffer_t StaticRingbuffer;
  uint8_t *ringBufferStorage = NULL;
  uint8_t *tempBuffer = NULL;
  bool en_ringbuff = false;
  volatile bool fillStopFlag = false;

  // FLAC callbacks, need static functions to bounce into c++ from c
  static FLAC__StreamDecoderReadStatus _read_cb(const FLAC__StreamDecoder *decoder, FLAC__byte buffer[], size_t *bytes, void *client_data)
  {
    return static_cast<AudioGeneratorFLAC *>(client_data)->read_cb(decoder, buffer, bytes);
  };
  static FLAC__StreamDecoderSeekStatus _seek_cb(const FLAC__StreamDecoder *decoder, FLAC__uint64 absolute_byte_offset, void *client_data)
  {
    return static_cast<AudioGeneratorFLAC *>(client_data)->seek_cb(decoder, absolute_byte_offset);
  };
  static FLAC__StreamDecoderTellStatus _tell_cb(const FLAC__StreamDecoder *decoder, FLAC__uint64 *absolute_byte_offset, void *client_data)
  {
    return static_cast<AudioGeneratorFLAC *>(client_data)->tell_cb(decoder, absolute_byte_offset);
  };
  static FLAC__StreamDecoderLengthStatus _length_cb(const FLAC__StreamDecoder *decoder, FLAC__uint64 *stream_length, void *client_data)
  {
    return static_cast<AudioGeneratorFLAC *>(client_data)->length_cb(decoder, stream_length);
  };
  static FLAC__bool _eof_cb(const FLAC__StreamDecoder *decoder, void *client_data)
  {
    return static_cast<AudioGeneratorFLAC *>(client_data)->eof_cb(decoder);
  };
  static FLAC__StreamDecoderWriteStatus _write_cb(const FLAC__StreamDecoder *decoder, const FLAC__Frame *frame, const FLAC__int32 *const buffer[], void *client_data)
  {
    return static_cast<AudioGeneratorFLAC *>(client_data)->write_cb(decoder, frame, buffer);
  };
  static void _metadata_cb(const FLAC__StreamDecoder *decoder, const FLAC__StreamMetadata *metadata, void *client_data)
  {
    static_cast<AudioGeneratorFLAC *>(client_data)->metadata_cb(decoder, metadata);
  };
  static void _error_cb(const FLAC__StreamDecoder *decoder, FLAC__StreamDecoderErrorStatus status, void *client_data)
  {
    static_cast<AudioGeneratorFLAC *>(client_data)->error_cb(decoder, status);
  };
  // Actual FLAC callbacks
  FLAC__StreamDecoderReadStatus read_cb(const FLAC__StreamDecoder *decoder, FLAC__byte buffer[], size_t *bytes);
  FLAC__StreamDecoderSeekStatus seek_cb(const FLAC__StreamDecoder *decoder, FLAC__uint64 absolute_byte_offset);
  FLAC__StreamDecoderTellStatus tell_cb(const FLAC__StreamDecoder *decoder, FLAC__uint64 *absolute_byte_offset);
  FLAC__StreamDecoderLengthStatus length_cb(const FLAC__StreamDecoder *decoder, FLAC__uint64 *stream_length);
  FLAC__bool eof_cb(const FLAC__StreamDecoder *decoder);
  FLAC__StreamDecoderWriteStatus write_cb(const FLAC__StreamDecoder *decoder, const FLAC__Frame *frame, const FLAC__int32 *const buffer[]);
  void metadata_cb(const FLAC__StreamDecoder *decoder, const FLAC__StreamMetadata *metadata);
  static char error_cb_str[64];
  void error_cb(const FLAC__StreamDecoder *decoder, FLAC__StreamDecoderErrorStatus status);
};

#endif
