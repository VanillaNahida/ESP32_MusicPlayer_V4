/*
  AudioFileSourceFS
  Input "file" to be used by AudioGenerator
  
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

#include "AudioFileSourceFS.h"
#include "AudioBusLock.h"
#include "AudioProfile.h"
#ifdef ESP32
#include "SPIFFS.h"
#endif

AudioFileSourceFS::AudioFileSourceFS(FS &fs, const char *filename)
{
  filesystem = &fs;
  open(filename);
}

bool AudioFileSourceFS::open(const char *filename)
{
#ifndef ESP32
  filesystem->begin();
#endif
  /* 打开文件同样要走 SPI 总线（读 FAT 目录项），必须和 TFT 刷屏互斥。
     之前这里没加锁：TFT 正好在这几毫秒里刷屏时，SD 的打开/寻道事务
     会和刷屏事务交错，表现为「偶发的打不开文件 / 播放到一半断掉」。 */
  AudioBusLock();
  f = filesystem->open(filename, "r");
  AudioBusUnlock();
  return f;
}

AudioFileSourceFS::~AudioFileSourceFS()
{
  if (f) close();
}

// 单次持锁读取的最大字节数。
// 若一次请求就把整个 ID3 标签（本机实测可达 355KB）读完，SPI 总线锁会被持有
// 数百毫秒（10MHz 下 355KB ≈ 285ms），core1 的刷屏会被彻底饿死，
// 表现为界面「概率性卡死」。分块后可保证单次持锁只有几毫秒。
#define AUDIO_BUS_READ_CHUNK 4096

uint32_t AudioFileSourceFS::read(void *data, uint32_t len)
{
  uint8_t *p = (uint8_t *)data;
  uint32_t total = 0;
  while (total < len)
  {
    uint32_t want = len - total;
    if (want > AUDIO_BUS_READ_CHUNK)
    {
      want = AUDIO_BUS_READ_CHUNK;
    }
    // SD 与 TFT 共用 SPI 总线：只包住这一小块传输，持锁时间极短，
    // 既避免与刷屏并发冲突，也不会长时间阻塞对方
    AUDIO_PROFILE_SD_BEGIN();  // 埋点：开始等锁（开关关闭时展开为空）
    AudioBusLock();
    AUDIO_PROFILE_SD_LOCKED(); // 埋点：等锁结束
    AUDIO_PROFILE_SD_IO_BEGIN();
    uint32_t n = f.read(p + total, want);
    AUDIO_PROFILE_SD_IO_DONE(); // 埋点：锁内实际读取耗时
    AudioBusUnlock();
    if (n == 0)
    {
      break;
    }
    total += n;
  }
  AUDIO_PROFILE_SD_BYTES(total); // 埋点：累加字节数与调用次数
  return total;
}

bool AudioFileSourceFS::seek(int32_t pos, int dir)
{
  AudioBusLock();
  bool ok = f.seek(pos, (dir == SEEK_SET) ? SeekSet : (dir == SEEK_CUR) ? SeekCur
                                                                       : SeekEnd);
  AudioBusUnlock();
  return ok;
}

bool AudioFileSourceFS::close()
{
  AudioBusLock();
  f.close();
  AudioBusUnlock();
  return true;
}

bool AudioFileSourceFS::isOpen()
{
  return f?true:false;
}

uint32_t AudioFileSourceFS::getSize()
{
  if (!f) return 0;
  return f.size();
}


