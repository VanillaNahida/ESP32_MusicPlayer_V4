/*
  LyricEncoding —— 歌词的字符编码适配

  为什么需要它：
  网上的 .lrc 歌词文件编码五花八门，除了 UTF-8 之外最常见的就是
  GBK / GB2312（Windows 记事本存「ANSI」在中文系统上就是 CP936=GBK），
  另外还有记事本存「Unicode」得到的 UTF-16LE/BE。把 GBK 当 UTF-8 用，
  整篇歌词就会变成乱码；更糟的是乱码码点在字库里没有对应字形，
  屏幕上往往连方框都不显示，直接一片空白。

  ESP32 的 Arduino 框架**没有 iconv**（已确认预编译库里没有 iconv_open 符号），
  所以这里自带一张 GBK→Unicode 表（GbkTable.h，由 tools/gen_gbk_table.py 生成）。

  ── 为什么是「逐行判定」而不是「整个文件判定一次」 ──

  实测遇到过这样一份 .lrc：正文是 UTF-8，但 [ti:]/作曲/编曲 那几行是 GBK。
  整个文件只做一次决定的话，无论选哪边都会毁掉另一半；而且
  这份文件里 GBK 的字节只占很小一部分，按「合法 UTF-8 占比」投票
  会得出「这是 UTF-8」的结论，于是那几行变成乱码 —— 
  实测现象就是标题显示成 "ůȪ?????? Hot Spring Affection"。

  所以改成逐行处理，每一行独立判断：

    1) 纯 ASCII                  → 两种编码完全一样，直接抄
    2) 非法 UTF-8                → 确定不是 UTF-8，按 GBK 解
    3) 合法 UTF-8 且码点"像中文" → 按 UTF-8 用
    4) 合法 UTF-8 但码点可疑     → 见下面「最麻烦的一类」

  ── 最麻烦的一类：GBK 字节碰巧是合法 UTF-8 ──

  「暖泉」的 GBK 是 C5AF C8AA，当作 UTF-8 读出来是 U+016F U+01EA —— 
  **完全合法**，只是变成了两个拉丁扩展字母。所以「是不是合法 UTF-8」
  这一条判据对它无效，必须再看「解出来的码点像不像中日韩文本」：
  真中文只会落在汉字/假名/谚文/全角/常用标点这些区间，
  落到拉丁扩展、注音、西里尔、希腊等区间的，基本就是 GBK 被误读了。

  对第 4 类行还要看整个文件的语境（两遍扫描）：
    · 文件里有 GBK 行，或者文件里本来就有中日韩文字 → 按 GBK 解
    · 否则（例如一整份西里尔/希腊文的 UTF-8 歌词）→ 保持 UTF-8 不动
  这样既修得了「中文歌词里混 GBK」，又不会误伤纯外文歌词。

  ── 仍然存在的边界 ──
  · GB18030 的 4 字节序列不支持（GBK 部分正常）；
  · 一份「UTF-8 中文歌词 + 一整行越南语/俄语」的文件里，
    那行外文会被当成可疑行按 GBK 试解 —— 属极罕见组合。
*/

#ifndef LYRIC_ENCODING_H
#define LYRIC_ENCODING_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 把任意编码的歌词字节流转成 UTF-8，写进调用方给的缓冲（总是以 '\0' 结尾）。

   返回写入的字节数（不含结束符）。outCap 不够时**按字符边界截断**并返回已写入的长度，
   不会写出半个 UTF-8 序列；参数非法（in/out 为空、outCap==0）返回 0。

   encName 回传识别结果（"ASCII" / "UTF-8" / "UTF-8(BOM)" / "UTF-16LE" /
   "UTF-16BE" / "GBK/GB2312" / "混合(UTF-8 + GBK)" / "empty"），供日志打印，可为 NULL。 */
size_t LyricEncoding_ToUtf8(const uint8_t *in, size_t inLen,
                            char *out, size_t outCap,
                            const char **encName);

/* 修复「标签声明 ISO-8859-1、实际写的是 GBK」造成的双重编码乱码。

   出处：一些中文 MP3 的 USLT 帧把编码标志位写成 0（=ISO-8859-1），
   而实际正文是 GBK。上游 AudioFileSourceID3 会老老实实按 Latin-1 把每个
   GBK 字节展开成一个 U+00XX 字符 —— 得到的是**完全合法的 UTF-8**，
   所以上面那套 UTF-8 校验根本发现不了，必须单独识别。

   判据（四条全部满足才动手，避免误伤真正的西欧歌词）：
     · 文本里所有码点都 ≤ U+00FF   —— 说明它就是「逐字节展开」的产物
     · 非 ASCII 码点 ≥ 4 个        —— 太少没有统计意义
     · 还原成原始字节后按 GBK 解码，无法映射的序列占比 ≤ 10%
     · 解码结果里中日韩字符 ≥ 4 个且占比 ≥ 60%

   就地改写 buf（cap 为缓冲总容量，含结束符位置）。返回 true 表示确实修复过。 */
bool LyricEncoding_RepairLatin1Mojibake(char *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif // LYRIC_ENCODING_H
