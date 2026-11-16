/*
  AlbumArtStore —— 进程级「当前曲目内嵌封面」存储

  为什么单独抽一个模块：
  专辑封面有三个来源，格式完全不同，但最终都只是「一份图片字节 + 一个版本号」：
      · MP3 / AAC : ID3v2 的 APIC 帧      —— 由 AudioFileSourceID3 解析
      · FLAC      : PICTURE 元数据块      —— 由 AudioGeneratorFLAC 解析
      · （WAV 基本不带封面）
  读取方是 UI 线程（Music_GetAlbumCover）和后台封面解码任务（AlbumArt.cpp）。
  以前这份存储直接长在 AudioFileSourceID3 里、且写入函数是私有的，
  结果 FLAC 那条路根本没法把封面放进来 —— 这正是「FLAC 封面读不出来」的原因之一。

  访问约定（重要，跨核）：
      · store() / release()      —— 只在解码任务（core0）调用
      · lock/unlock + data()/size() —— 后台封面解码任务读取图片时必须持锁，
        否则解码任务换歌时会把缓冲 free 掉，读侧就是 use-after-free
      · revision()               —— 每次 store() 自增，UI 用它判断要不要重新解码
*/

#ifndef ALBUMARTSTORE_H
#define ALBUMARTSTORE_H

#include <stdint.h>
#include <stddef.h>

/* 封面字节数的上限。
   为什么是 2MB：FLAC 的 PICTURE 块常见 500×500~1500×1500，JPEG 压缩后
   多在几十 KB~1.x MB，1MB 会误伤一部分正常封面。
   注意 MP3 那条路到不了这个值 —— ID3 标签本身就被 MAX_ID3_SIZE(384KB) 卡住了，
   所以放宽它实际上只影响 FLAC。真正决定能不能显示的还是后台解码器：
   JPEG 走 tjpgd（分块解码，占用小，大图没问题），
   PNG 走 lodepng（需要 w*h*4 的内部堆缓冲，大 PNG 会分配失败）。 */
#define ALBUMART_MAX_BYTES (2u * 1024u * 1024u)

/* 「无限等待」的超时值，语义等同于 FreeRTOS 的 portMAX_DELAY。
   不要直接把 portMAX_DELAY 传进来：pdMS_TO_TICKS() 在 32 位下会溢出。 */
#define ALBUMART_WAIT_FOREVER 0xFFFFFFFFu

namespace AlbumArtStore
{

/* 存入一份封面（内部会拷贝，调用方可以立刻释放自己的缓冲）。
   返回 true 表示确实存下了。
   长度小于 8 字节（连图片头都没有）或超过 ALBUMART_MAX_BYTES 会被拒绝。 */
bool store(const uint8_t *data, size_t len);

const uint8_t *data();      // 无封面时返回 nullptr
size_t size();
uint32_t revision();        // 每 store() 一次自增；0 表示从未有过封面

void release();             // 释放封面缓冲（换歌时调用）

// 读取期间必须持锁
bool lock(uint32_t timeoutMs);   // timeoutMs 可为 ALBUMART_WAIT_FOREVER
void unlock();

} // namespace AlbumArtStore

#endif // ALBUMARTSTORE_H
