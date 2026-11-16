/*
  AudioFileSourceID3.h
  ID3 tag parser based on Audio::read_ID3_Header logic.

  Copyright (C) 2017  Earle F. Philhower, III
  Modified 2026 – complete rewrite of tag parsing, removing AudioFileSourceUnsync.
  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.
*/

#ifndef _AUDIOFILESOURCEID3_H
#define _AUDIOFILESOURCEID3_H

#include <Arduino.h>
#include "AudioFileSource.h"
#include <vector>
#include <memory>

class AudioFileSourceID3 : public AudioFileSource
{
  public:
    AudioFileSourceID3(AudioFileSource *src);
    virtual ~AudioFileSourceID3() override;
    
    virtual uint32_t read(void *data, uint32_t len) override;
    virtual bool seek(int32_t pos, int dir) override;
    virtual bool close() override;
    virtual bool isOpen() override;
    virtual uint32_t getSize() override;
    virtual uint32_t getPos() override;

    // ===== 内嵌专辑封面（APIC/PIC 帧）访问接口 =====
    // 解析到封面时会拷贝一份到 PSRAM（失败则回退内部堆），供 UI 解码显示
    static const uint8_t *pictureData();  // 封面原始数据（通常是 JPEG），无则 nullptr
    static size_t pictureSize();          // 封面数据长度
    static uint32_t pictureRevision();    // 每次解析到新封面自增，供 UI 判断是否需要刷新
    static void releasePicture();         // 释放封面缓冲（切歌时调用）
    // 封面缓冲可能被解码任务在换歌时释放，UI 读取/解码期间必须加锁
    static bool pictureLock(uint32_t timeoutMs);
    static void pictureUnlock();

    // ===== 内嵌歌词（USLT / v2.2 的 ULT 帧）访问接口 =====
    /* 解析到「非同步歌词」时会以 UTF-8 另存一份，供播放器落盘成
       /lrc/<歌名>.lrc，或直接显示。

       使用约定：只在**同步解析**之后读取（即自己调用 read() 触发 ID3 解析，
       返回后立刻取用）。重建播放列表的扫描器就是这么用的。
       SYLT（同步歌词）是带时间戳的二进制结构，不在这里保存。 */
    static const char *lyricsText();  // UTF-8 歌词正文，无则 nullptr
    static bool lyricsIsSynced();     // 正文里是否自带 [mm:ss] 时间标签
    static void clearLyrics();        // 释放歌词缓冲（换歌 / 扫描结束后调用）

  private:
    // Parse the ID3 tag from a contiguous buffer (already unsync-decoded if needed)
    void parseID3Frames(const uint8_t* buf, size_t len, uint8_t version);
    static void setPicture(const uint8_t *data, size_t len);
    
    AudioFileSource *src;
    bool checked;
};

#endif