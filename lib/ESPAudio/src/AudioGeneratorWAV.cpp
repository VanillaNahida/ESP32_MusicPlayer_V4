/*
    AudioGeneratorWAV
    Audio output generator that reads 8 and 16-bit WAV files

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

#include "AudioGeneratorWAV.h"
#include "AudioLoopBudget.h"

AudioGeneratorWAV::AudioGeneratorWAV()
{
    running = false;
    file = NULL;
    output = NULL;
    buffSize = 4096;
    buff = NULL;
    buffPtr = 0;
    buffLen = 0;
    isFloat = false;
}

AudioGeneratorWAV::~AudioGeneratorWAV()
{
    free(buff);
    buff = NULL;
}

bool AudioGeneratorWAV::stop()
{
    if (!running)
    {
        return true;
    }
    running = false;
    free(buff);
    buff = NULL;
    output->stop();
    return file->close();
}

bool AudioGeneratorWAV::isRunning()
{
    return running;
}

// Handle buffered reading, reload each time we run out of data
bool AudioGeneratorWAV::GetBufferedData(int bytes, void *dest)
{
    if (!running)
    {
        return false; // Nothing to do here!
    }
    uint8_t *p = reinterpret_cast<uint8_t *>(dest);
    while (bytes--)
    {
        // Potentially load next batch of data...
        if (buffPtr >= buffLen)
        {
            buffPtr = 0;
            uint32_t toRead = availBytes > buffSize ? buffSize : availBytes;
            buffLen = file->read(buff, toRead);
            availBytes -= buffLen;
        }
        if (buffPtr >= buffLen)
        {
            return false; // No data left!
        }
        *(p++) = buff[buffPtr++];
    }
    return true;
}

/* 把「左对齐 32 位」的样本落到 lastSample[] 里。

   ⚠ 这里曾经是本文件最严重的 bug：
   lastSample[] 的类型由 CONFIG_DAC_32bit 决定（见 AudioGenerator.h）——
   本工程**没有**定义它，所以 lastSample 是 int16_t[2]。
   而原实现无条件按 32 位写：
       lastSample[L] = sample << 16;      // 16bit 源
       lastSample[L] = (u8 - 128) << 24;  // 8bit 源
   赋给 int16_t 后只保留低 16 位，而这些值的低 16 位**恒为 0** ——
   结果就是 WAV 播出来一片静音，而日志里一切正常（解码器 begin/loop 都成功）。
   24 位源则会被截成「中间 16 位」，是失真而不是静音，更不容易发现。
   32 位源更糟：原来是 GetBufferedData(4, &lastSample[LEFT])，
   往 2 字节的槽里写 4 字节，直接把 lastSample[1] 踩坏。

   现在统一先算出左对齐 32 位值，再由这个函数按编译配置落地。 */
#ifdef CONFIG_DAC_32bit
static inline void wavStoreSample(int32_t &dst, int32_t lj32) { dst = lj32; }
#else
static inline void wavStoreSample(int16_t &dst, int32_t lj32) { dst = (int16_t)(lj32 >> 16); }
#endif

/* IEEE float 样本（约定范围 [-1,1]）→ 左对齐 32 位整数。
   ⚠ 必须用 double 做乘法：在 float 下 1.0f * 2147483647.0f 会先舍入成
   2147483648.0f，再转 int32 就是溢出（UB，实测常得到 INT32_MIN ——
   也就是音频满幅反向爆音）。用 double 则恰好得到 INT32_MAX，不溢出。
   ⚠ NaN/±Inf 必须挡掉：它们参与任何比较都为假（NaN），
   会从下面的 clamp 里漏过去。`!(f > -1.0f)` 这种写法同时覆盖
   「f <= -1」和「f 是 NaN」两种情况。 */
static inline int32_t wavFloatToLj32(float f)
{
    if (!(f > -1.0f))
    {
        f = -1.0f; // 含 f <= -1 与 NaN
    }
    else if (f > 1.0f)
    {
        f = 1.0f;
    }
    return (int32_t)((double)f * 2147483647.0);
}

bool AudioGeneratorWAV::loop()
{
  /* 刻意不带初值：本函数有多处 `goto done`，带初值的局部变量会编译不过 */
  uint32_t budgetStart;
  uint32_t sentSamples;

  if (!running)
  {
    goto done; // Nothing to do here!
  }

  // First, try and push in the stored sample.  If we can't, then punt and try later
  if (!output->ConsumeSample(lastSample))
  {
    goto done; // Can't send, but no error detected
  }

  /* 【有界化】见 AudioLoopBudget.h。
     下面的 do/while 默认「I2S 写入迟早会阻塞」从而自然退出；
     一旦写入一直不阻塞，ConsumeSample 就永远返回 true、循环永不退出，
     结果是 UI 全部失灵 + core0 看门狗复位。 */
  budgetStart = millis();
  sentSamples = 0;

    // Try and stuff the buffer one sample at a time
    do
    {
        // 每个声道先算成「左对齐 32 位」，最后统一落地（见 wavStoreSample）
        int32_t l32 = 0;
        int32_t r32 = 0;

        if (bitsPerSample == 8)
        {
            uint8_t u8s; // For read u8 sample
            if (!GetBufferedData(1, &u8s))
            {
                stop();
            }
            // 无符号 8 位 → 有符号，左对齐到 32 位
            l32 = ((int32_t)u8s - 128) << 24;
            if (channels == 2)
            {
                if (!GetBufferedData(1, &u8s))
                {
                    stop();
                }
                r32 = ((int32_t)u8s - 128) << 24;
            }
            else
            {
                r32 = l32;
            }
        }
        else if (bitsPerSample == 16)
        {
            int16_t s16;
            if (!GetBufferedData(2, &s16))
            {
                stop();
            }
            l32 = ((int32_t)s16) << 16;
            if (channels == 2)
            {
                if (!GetBufferedData(2, &s16))
                {
                    stop();
                }
                r32 = ((int32_t)s16) << 16;
            }
            else
            {
                r32 = l32;
            }
        }
        else if (bitsPerSample == 24)
        {
            uint8_t b[3]; // 临时存储 3 字节小端数据

            // ---- 读取左声道 ----
            if (!GetBufferedData(3, b))
            {
                stop();
            }
            int32_t s24 = (int32_t)(b[0] | (b[1] << 8) | (b[2] << 16));
            // 24位有符号数符号扩展：如果最高位（bit23）为1，则扩展高8位为全1
            if (s24 & 0x800000)
            {
                s24 |= (int32_t)0xFF000000;
            }
            // 左对齐：左移 8 位，使 24 位数据占据高 24 位
            l32 = s24 << 8;

            // ---- 读取右声道 ----
            if (channels == 2)
            {
                if (!GetBufferedData(3, b))
                {
                    stop();
                }
                s24 = (int32_t)(b[0] | (b[1] << 8) | (b[2] << 16));
                if (s24 & 0x800000)
                {
                    s24 |= (int32_t)0xFF000000;
                }
                r32 = s24 << 8;
            }
            else
            {
                // 单声道：左右相同
                r32 = l32;
            }
        }
        else // bitsPerSample == 32
        {
            if (isFloat)
            {
                /* IEEE float：读成 float 再换算成左对齐 32 位（见 wavFloatToLj32）。 */
                float f;
                if (!GetBufferedData(4, &f))
                {
                    stop();
                }
                l32 = wavFloatToLj32(f);
                if (channels == 2)
                {
                    if (!GetBufferedData(4, &f))
                    {
                        stop();
                    }
                    r32 = wavFloatToLj32(f);
                }
                else
                {
                    r32 = l32;
                }
            }
            else
            {
                /* 必须读进一个真正的 4 字节变量。
                   原实现是 GetBufferedData(4, &lastSample[LEFT])，
                   在 16 位配置下 lastSample 每个槽只有 2 字节，
                   4 字节写入会越过 lastSample[1]，踩坏对象内存。 */
                int32_t s32;
                if (!GetBufferedData(4, &s32))
                {
                    stop();
                }
                l32 = s32;
                if (channels == 2)
                {
                    if (!GetBufferedData(4, &s32))
                    {
                        stop();
                    }
                    r32 = s32;
                }
                else
                {
                    r32 = l32;
                }
            }
        }

        wavStoreSample(lastSample[AudioOutput::LEFTCHANNEL], l32);
        wavStoreSample(lastSample[AudioOutput::RIGHTCHANNEL], r32);

        /* 到量 / 超时就把控制权交还给 Music_Loop()（它还要收 UI 命令，
           而且必须定期让出 CPU，否则 core0 的 IDLE 任务被饿死会触发看门狗复位）。
           此时 lastSample 还没送出去，下一次进入本函数时由开头那句补上，不丢样本。 */
        if ((++sentSamples >= AUDIO_LOOP_MAX_SAMPLES) ||
            ((millis() - budgetStart) >= AUDIO_LOOP_MAX_MS))
        {
            break;
        }
    } while (running && output->ConsumeSample(lastSample));

done:
    file->loop();
    output->loop();

    return running;
}

static const char *MapWavTagToFlac(uint32_t id)
{
    switch (id)
    {
    case 0x54524149:
        return "ARTIST"; // "IART"
    case 0x4d414e49:
        return "TITLE"; // "INAM"
    case 0x44525049:
        return "ALBUM"; // "IPRD"
    case 0x544d4349:
        return "COMMENT"; // "ICMT"
    case 0x504f4349:
        return "COPYRIGHT"; // "ICOP"
    case 0x44524349:
        return "DATE"; // "ICRD"
    case 0x524e4749:
        return "GENRE"; // "IGNR"
    case 0x4b525449:
        return "TRACKNUMBER"; // "ITRK"
    default:
        return nullptr; // 不识别则忽略
    }
}

bool AudioGeneratorWAV::ReadWAVInfo()
{
    uint32_t u32;
    uint16_t u16;
    int toSkip;
    uint16_t audioFormat;

    // ---- RIFF 头部校验 (省略，与原代码相同) ----
    if (!ReadU32(&u32))
    {
        log_printf("AudioGeneratorWAV::ReadWAVInfo: failed to read WAV data\n");
        return false;
    };
    if (u32 != 0x46464952)
    {
        log_printf("AudioGeneratorWAV::ReadWAVInfo: cannot read WAV, invalid RIFF header\n");
        return false;
    }

    // Skip ChunkSize
    if (!ReadU32(&u32))
    {
        log_printf("AudioGeneratorWAV::ReadWAVInfo: failed to read WAV data\n");
        return false;
    };

    // Format == "WAVE"
    if (!ReadU32(&u32))
    {
        log_printf("AudioGeneratorWAV::ReadWAVInfo: failed to read WAV data\n");
        return false;
    };
    if (u32 != 0x45564157)
    {
        log_printf("AudioGeneratorWAV::ReadWAVInfo: cannot read WAV, invalid WAVE header\n");
        return false;
    }

    // ---- 查找 "fmt " ----
    while (1)
    {
        if (!ReadU32(&u32))
            return false;
        if (u32 == 0x20746d66)
            break;
    };

    // ---- 读取 fmt chunk ----
    uint32_t fmtChunkSize;
    if (!ReadU32(&fmtChunkSize))
        return false;

    // 读取标准字段（16 字节）
    if (!ReadU16(&audioFormat))
        return false;
    if (!ReadU16(&channels))
        return false;
    if ((channels < 1) || (channels > 2))
    {
        log_printf("Only mono/stereo supported\n");
        return false;
    }
    if (!ReadU32(&sampleRate))
        return false;
    if (!ReadU32(&u32))
        return false; // byteRate
    if (!ReadU16(&u16))
        return false; // blockAlign
    if (!ReadU16(&bitsPerSample))
        return false;

    /* ---- 处理扩展格式 ----
       支持三种 format tag：
         0x0001 PCM           —— 整数样本（8/16/24/32 位）
         0x0003 IEEE float    —— 32 位浮点样本
                                 （DAW / ffmpeg 导出的「声道测试」「母带」类文件常见）
         0xFFFE EXTENSIBLE    —— 真实格式藏在 SubFormat GUID 里
                                 （多声道、24bit、>2 声道的标准写法都走这个）
       其余（0x0002 ADPCM、0x0006 A-law、0x0055 MP3-in-WAV…）仍然明确拒绝。 */
    isFloat = false;
    if (audioFormat == 1 || audioFormat == 3)
    {
        isFloat = (audioFormat == 3);
        /* ⚠ 原来是 `toSkip = fmtChunkSize - 16; while (toSkip--)`：
           fmtChunkSize 是 uint32，若小于 16 会算出巨大值再赋给 int，
           而负数 `toSkip--` 恒为真 → 死循环。统一夹到 >= 0。 */
        toSkip = (fmtChunkSize > 16) ? (int)(fmtChunkSize - 16) : 0;
        while (toSkip-- > 0)
        {
            uint8_t ign;
            ReadU8(&ign);
        }
    }
    else if (audioFormat == 0xFFFE)
    {
        uint16_t cbSize;
        if (!ReadU16(&cbSize))
            return false;
        if (cbSize < 22)
            return false;
        uint16_t validBits;
        if (!ReadU16(&validBits))
            return false;
        uint32_t channelMask;
        if (!ReadU32(&channelMask))
            return false;
        uint8_t guid[16];
        for (int i = 0; i < 16; i++)
            ReadU8(&guid[i]);
        uint32_t subFormat;
        memcpy(&subFormat, guid, 4);
        /* GUID 的前 2 字节就是真正的 format tag：1 = PCM，3 = IEEE float。
           之前只认 PCM，于是「24bit 或多声道的浮点 wav」会被误报成
           「Not PCM subformat」而拒绝。 */
        if (subFormat == 0x00000001)
        {
            isFloat = false;
        }
        else if (subFormat == 0x00000003)
        {
            isFloat = true;
        }
        else
        {
            log_printf("Unsupported EXTENSIBLE subformat 0x%08X\n", subFormat);
            return false;
        }
        int remaining = (cbSize > 22) ? (int)(cbSize - 22) : 0;
        while (remaining-- > 0)
        {
            uint8_t ign;
            ReadU8(&ign);
        }
    }
    else
    {
        log_printf("Unsupported audio format 0x%04X\n", audioFormat);
        return false;
    }

    /* 浮点 WAV 每个样本就是一个 32 位 IEEE float，不存在别的位宽。 */
    if (isFloat && bitsPerSample != 32)
    {
        log_printf("Float WAV with %u bits/sample is not supported\n", bitsPerSample);
        return false;
    }

    // ---- 位深检查（允许 8/16/24/32） ----
    if ((bitsPerSample != 8) && (bitsPerSample != 16) && (bitsPerSample != 24) && (bitsPerSample != 32))
    {
        log_printf("Unsupported bits per sample\n");
        return false;
    }

    // ===== 查找 "data" 并解析 LIST =====
    do
    {
        if (!ReadU32(&u32))
            return false;
        if (u32 == 0x61746164)
            break; // "data"

        uint32_t chunkSize;
        if (!ReadU32(&chunkSize))
            return false;

        if (u32 == 0x5453494c)
        { // "LIST"
            uint32_t listType;
            if (!ReadU32(&listType))
                return false;
            uint32_t bytesLeft = chunkSize - 4;

            if (listType == 0x4f464e49)
            { // "INFO"
                while (bytesLeft > 8)
                {
                    uint32_t subId, subSize;
                    if (!ReadU32(&subId))
                        break;
                    if (!ReadU32(&subSize))
                        break;
                    bytesLeft -= 8;
                    if (bytesLeft < subSize)
                    {
                        if (bytesLeft > 0)
                            file->seek(bytesLeft, SEEK_CUR);
                        bytesLeft = 0;
                        break;
                    }
                    char *dataBuf = (char *)malloc(subSize + 1);
                    if (dataBuf)
                    {
                        if (file->read((uint8_t *)dataBuf, subSize) == subSize)
                        {
                            dataBuf[subSize] = '\0';
                            const char *flacKey = MapWavTagToFlac(subId);
                            if (flacKey)
                            {
                                cb.md(flacKey, false, dataBuf);
                            }
                        }
                        free(dataBuf);
                    }
                    else
                    {
                        file->seek(subSize, SEEK_CUR);
                    }
                    bytesLeft -= subSize;
                    // 处理奇数字节填充
                    if (subSize % 2 == 1 && bytesLeft > 0)
                    {
                        uint8_t pad;
                        file->read(&pad, 1);
                        bytesLeft--;
                    }
                }
                if (bytesLeft > 0)
                    file->seek(bytesLeft, SEEK_CUR);
            }
            else
            {
                file->seek(bytesLeft, SEEK_CUR);
            }
        }
        else
        {
            // 其他块直接跳过
            file->seek(chunkSize, SEEK_CUR);
        }
    } while (1);

    // ---- 读取 data 块大小 ----
    if (!ReadU32(&u32))
        return false;
    availBytes = u32;

    // ===== 计算并回调总时长 =====
    uint32_t blockAlign = channels * (bitsPerSample / 8);
    if (blockAlign > 0 && sampleRate > 0 && availBytes >= blockAlign)
    {
        output->SetRate(sampleRate);
        output->SetBitsPerSample(bitsPerSample);
        output->SetChannels(channels);
        uint64_t totalSamples = availBytes / blockAlign;
        uint64_t totalMs = totalSamples * 1000 / sampleRate;
        char msStr[32];
        sprintf(msStr, "%llu", totalMs);
        cb.md("tlen", false, msStr);
    }

    // ---- 分配缓冲区 ----
    buff = (uint8_t *)malloc(buffSize);
    if (!buff)
        return false;
    buffPtr = 0;
    buffLen = 0;

    return true;
}

bool AudioGeneratorWAV::begin(AudioFileSource *source, AudioOutput *output)
{
    if (!source)
    {
        log_printf("AudioGeneratorWAV::begin: failed: invalid source\n");
        return false;
    }
    file = source;
    if (!output)
    {
        log_printf("AudioGeneratorWAV::begin: invalid output\n");
        return false;
    }
    this->output = output;
    if (!file->isOpen())
    {
        log_printf("AudioGeneratorWAV::begin: file not open\n");
        return false;
    } // Error

    if (!ReadWAVInfo())
    {
        log_printf("AudioGeneratorWAV::begin: failed during ReadWAVInfo\n");
        return false;
    }

    if (!output->SetRate(sampleRate))
    {
        log_printf("AudioGeneratorWAV::begin: failed to SetRate in output\n");
        return false;
    }
    if (!output->SetChannels(channels))
    {
        log_printf("AudioGeneratorWAV::begin: failed to SetChannels in output\n");
        return false;
    }
    if (!output->begin())
    {
        log_printf("AudioGeneratorWAV::begin: output's begin did not return true\n");
        return false;
    }

    running = true;

    return true;
}
