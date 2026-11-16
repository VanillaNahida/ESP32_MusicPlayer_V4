/*
  AudioBusLock —— SPI 总线互斥

  TFT_eSPI 直接操作 SPI 寄存器（非 DMA 路径），而 SD 卡 / 触摸走 ESP-IDF 的
  SPI 驱动，两者共用同一个 SPI 外设却没有任何仲裁。并发访问时 IDF 驱动可能
  等不到完成中断，SPI 事务永远无法结束 —— 表现为界面卡死 / 花屏。

  重要：锁的持有范围必须尽可能小，只包住真正的 SPI 传输。
  例如把整段音频解码包起来是错的：一次解码会填满 I2S 缓冲（约 90ms）
  再阻塞等待（最多 100ms），持锁近 200ms，会把刷屏彻底饿死。
*/
#ifndef _AUDIOBUSLOCK_H
#define _AUDIOBUSLOCK_H

#ifdef __cplusplus
extern "C" {
#endif

void AudioBusInit(void);
void AudioBusLock(void);
void AudioBusUnlock(void);

#ifdef __cplusplus
}
#endif

#endif /* _AUDIOBUSLOCK_H */
