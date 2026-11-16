/*
  LyricEncoding 实现 —— 设计说明见 LyricEncoding.h
*/

#include "LyricEncoding.h"

#include <string.h>
#include <stdlib.h>
#include "GbkTable.h"
#include "esp_heap_caps.h"

/* 优先放 PSRAM。
   歌词文件上限 32KB，GBK→UTF-8 转换的中间缓冲要 1.5 倍（约 48KB），
   而内部堆总共只有一百多 KB —— 从内部堆要这么多很容易把其它分配挤失败。
   本板有 8MB PSRAM，能放就放那儿。 */
static void *lyricAlloc(size_t n)
{
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
    if (p == nullptr)
    {
        p = heap_caps_malloc(n, MALLOC_CAP_8BIT);
    }
    return p;
}

/* ================= 小工具 ================= */

/* 一个码点需要几个 UTF-8 字节 */
static inline size_t utf8Len(uint32_t cp)
{
    if (cp < 0x80) return 1;
    if (cp < 0x800) return 2;
    if (cp < 0x10000) return 3;
    return 4;
}

/* 把一个码点写成 UTF-8，返回写入字节数；空间不够返回 0（不写半截） */
static inline size_t utf8Put(char *out, size_t cap, uint32_t cp)
{
    size_t n = utf8Len(cp);
    if (cap < n) return 0;
    if (n == 1)
    {
        out[0] = (char)cp;
    }
    else if (n == 2)
    {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
    }
    else if (n == 3)
    {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
    }
    else
    {
        out[0] = (char)(0xF0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (char)(0x80 | (cp & 0x3F));
    }
    return n;
}

/* 读一个 UTF-8 码点；返回消耗的字节数，非法返回 0 */
static size_t utf8Get(const uint8_t *p, size_t n, uint32_t *cp)
{
    if (n == 0) return 0;
    uint8_t c = p[0];
    if (c < 0x80) { *cp = c; return 1; }

    size_t extra;
    uint32_t v;
    if ((c & 0xE0) == 0xC0) { extra = 1; v = c & 0x1Fu; }
    else if ((c & 0xF0) == 0xE0) { extra = 2; v = c & 0x0Fu; }
    else if ((c & 0xF8) == 0xF0) { extra = 3; v = c & 0x07u; }
    else return 0;

    if (n < extra + 1) return 0;
    for (size_t k = 1; k <= extra; k++)
    {
        if ((p[k] & 0xC0) != 0x80) return 0;
        v = (v << 6) | (p[k] & 0x3Fu);
    }
    if (extra == 1 && v < 0x80) return 0;         // 过长编码
    if (extra == 2 && v < 0x800) return 0;
    if (extra == 3 && v < 0x10000) return 0;
    if (v >= 0xD800 && v <= 0xDFFF) return 0;     // 代理区
    if (v > 0x10FFFF) return 0;
    *cp = v;
    return extra + 1;
}

/* 中日韩文字（汉字 / 假名 / 谚文 / 全角形式） */
static bool looksCjk(uint32_t cp)
{
    return (cp >= 0x2E80 && cp <= 0x9FFF) ||
           (cp >= 0x3040 && cp <= 0x30FF) ||
           (cp >= 0xAC00 && cp <= 0xD7AF) ||
           (cp >= 0xF900 && cp <= 0xFAFF) ||
           (cp >= 0xFF00 && cp <= 0xFFEF) ||
           (cp >= 0x20000 && cp <= 0x2FA1F);
}

/* 「像正常中文/日文/韩文歌词该有的字符」白名单。

   为什么需要它：GBK 汉字的字节经常**碰巧构成合法的 UTF-8 序列**。
   例如「暖泉」的 GBK 是 C5AF C8AA，作为 UTF-8 读出来是 U+016F U+01EA —— 
   完全合法，只是变成了两个拉丁扩展字母。光靠「是不是合法 UTF-8」根本发现不了，
   必须再看「解出来的码点像不像中文文本」。
   真正的中文/日文歌词只会落在下面这些区间里；
   落到拉丁扩展、注音符号、西里尔、希腊等区间的，基本就是 GBK 被误读了。 */
static bool isSaneCp(uint32_t cp)
{
    if (cp < 0x80) return true;                          // ASCII
    if (cp >= 0x00A0 && cp <= 0x00FF) return true;       // 西欧重音（é ü ñ ° ×）
    if (cp >= 0x2000 && cp <= 0x206F) return true;       // 常用标点（— ‘ ’ “ ” …）
    if (cp >= 0x20A0 && cp <= 0x20CF) return true;       // 货币符号
    if (cp >= 0x2190 && cp <= 0x22FF) return true;       // 箭头 / 数学符号
    if (cp >= 0x2460 && cp <= 0x24FF) return true;       // 带圈字符
    if (cp >= 0x25A0 && cp <= 0x27BF) return true;       // 几何图形 / 杂项符号
    if (cp >= 0x3000 && cp <= 0x303F) return true;       // 中日韩标点
    if (cp >= 0x3040 && cp <= 0x30FF) return true;       // 假名
    if (cp >= 0x3100 && cp <= 0x312F) return true;       // 注音
    if (cp >= 0x31C0 && cp <= 0x31EF) return true;       // 笔画
    if (cp >= 0x3200 && cp <= 0x33FF) return true;       // 中日韩兼容
    if (cp >= 0x3400 && cp <= 0x4DBF) return true;       // 扩展 A
    if (cp >= 0x4E00 && cp <= 0x9FFF) return true;       // 基本汉字
    if (cp >= 0xAC00 && cp <= 0xD7AF) return true;       // 谚文
    if (cp >= 0xF900 && cp <= 0xFAFF) return true;       // 兼容汉字
    if (cp >= 0xFE10 && cp <= 0xFE4F) return true;       // 竖排 / 兼容形式
    if (cp >= 0xFF00 && cp <= 0xFFEF) return true;       // 全角半角
    if (cp >= 0x20000 && cp <= 0x2FA1F) return true;     // 扩展 B 及以后
    return false;
}

/* ================= 三种解码器（都不写结束符，返回写入长度） ================= */

/* 按 UTF-8 拷贝；非法字节写成 '?'（ASCII，一定在字库里，比 U+FFFD 更容易看见） */
static size_t sanitizeUtf8(const uint8_t *in, size_t n, char *out, size_t cap)
{
    size_t i = 0, o = 0;
    while (i < n)
    {
        uint32_t cp;
        size_t used = utf8Get(in + i, n - i, &cp);
        if (used == 0)
        {
            if (o >= cap) break;
            out[o++] = '?';
            i++;
            continue;
        }
        size_t w = utf8Put(out + o, cap - o, cp);
        if (w == 0) break;
        o += w;
        i += used;
    }
    return o;
}

/* GBK/GB2312 → UTF-8 */
static size_t gbkToUtf8(const uint8_t *in, size_t n, char *out, size_t cap)
{
    size_t i = 0, o = 0;
    while (i < n)
    {
        uint32_t cp;
        size_t used = 1;

        uint8_t c = in[i];
        if (c < 0x80)
        {
            cp = c;
        }
        else if (c == 0x80)
        {
            cp = GBK_EURO; // CP936 把 0x80 定义为欧元符号
        }
        else if (i + 1 < n)
        {
            uint32_t u = gbkLookup(c, in[i + 1]);
            used = 2;
            cp = u ? u : '?'; // 未定义序列：吃掉两个字节
        }
        else
        {
            cp = '?'; // 落单的尾字节
        }

        size_t w = utf8Put(out + o, cap - o, cp);
        if (w == 0) break;
        o += w;
        i += used;
    }
    return o;
}

/* UTF-16 → UTF-8 */
static size_t utf16ToUtf8(const uint8_t *in, size_t n, bool bigEndian, char *out, size_t cap)
{
    size_t i = 0, o = 0;
    while (i + 1 < n)
    {
        uint32_t u = bigEndian ? ((uint32_t)in[i] << 8) | in[i + 1]
                               : ((uint32_t)in[i + 1] << 8) | in[i];
        i += 2;
        if (u == 0) continue;

        uint32_t cp = u;
        if (u >= 0xD800 && u <= 0xDBFF && i + 1 < n)
        {
            uint32_t lo = bigEndian ? ((uint32_t)in[i] << 8) | in[i + 1]
                                    : ((uint32_t)in[i + 1] << 8) | in[i];
            if (lo >= 0xDC00 && lo <= 0xDFFF)
            {
                cp = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                i += 2;
            }
            else
            {
                cp = '?';
            }
        }
        else if (u >= 0xD800 && u <= 0xDFFF)
        {
            cp = '?';
        }

        size_t w = utf8Put(out + o, cap - o, cp);
        if (w == 0) break;
        o += w;
    }
    return o;
}

/* ================= 逐行判定 ================= */

#define LINE_ALL_ASCII 0  // 纯 ASCII：两种编码一样，直接抄
#define LINE_UTF8 1       // 合法 UTF-8，且码点都"像中文文本"
#define LINE_AMBIGUOUS 2  // 合法 UTF-8，但码点可疑（很可能是 GBK 被误读）
#define LINE_GBK 3        // 非法 UTF-8：确定不是 UTF-8

/* 给一行分类。hasNonAscii 回传这一行是否含非 ASCII 字节。 */
static int classifyLine(const uint8_t *p, size_t n, bool *hasNonAscii)
{
    bool nonAscii = false, valid = true, suspicious = false;
    size_t i = 0;
    while (i < n)
    {
        uint32_t cp;
        size_t used = utf8Get(p + i, n - i, &cp);
        if (used == 0)
        {
            valid = false;
            nonAscii = true; // 至少这个字节 ≥ 0x80
            i++;
            continue;
        }
        if (cp >= 0x80)
        {
            nonAscii = true;
            if (!isSaneCp(cp)) suspicious = true;
        }
        i += used;
    }
    if (hasNonAscii) *hasNonAscii = nonAscii;
    if (!nonAscii) return LINE_ALL_ASCII;
    if (!valid) return LINE_GBK;
    return suspicious ? LINE_AMBIGUOUS : LINE_UTF8;
}

/* GBK 解出来像不像中文（用于给"可疑"行做最后裁决） */
static bool gbkLooksLikeChinese(const uint8_t *p, size_t n, char *scratch, size_t scratchCap)
{
    size_t gl = gbkToUtf8(p, n, scratch, scratchCap);
    size_t j = 0, cjk = 0, bad = 0, total = 0;
    while (j < gl)
    {
        uint32_t cp;
        size_t used = utf8Get((const uint8_t *)scratch + j, gl - j, &cp);
        if (used == 0) break;
        total++;
        if (cp == '?') bad++;
        else if (looksCjk(cp)) cjk++;
        j += used;
    }
    return (total > 0) && (cjk > 0) && (cjk >= bad) && (bad * 5 <= total);
}

/* ================= 对外接口 ================= */

size_t LyricEncoding_ToUtf8(const uint8_t *in, size_t inLen,
                            char *out, size_t outCap,
                            const char **encName)
{
    if (encName) *encName = "?";
    if (in == nullptr || out == nullptr || outCap == 0) return 0;
    out[0] = 0;
    if (inLen == 0) { if (encName) *encName = "empty"; return 0; }

    /* 1) BOM 优先 —— 有 BOM 就是明确的自我声明，不需要任何猜测 */
    if (inLen >= 3 && in[0] == 0xEF && in[1] == 0xBB && in[2] == 0xBF)
    {
        if (encName) *encName = "UTF-8(BOM)";
        in += 3;
        inLen -= 3;
    }
    else if (inLen >= 2 && in[0] == 0xFF && in[1] == 0xFE)
    {
        if (encName) *encName = "UTF-16LE";
        size_t n = utf16ToUtf8(in + 2, inLen - 2, false, out, outCap - 1);
        out[n] = 0;
        return n;
    }
    else if (inLen >= 2 && in[0] == 0xFE && in[1] == 0xFF)
    {
        if (encName) *encName = "UTF-16BE";
        size_t n = utf16ToUtf8(in + 2, inLen - 2, true, out, outCap - 1);
        out[n] = 0;
        return n;
    }

    /* 2) 第一遍：判断这个文件的"语境"
          · anyCertainGbk —— 存在一整行非法 UTF-8 的行，说明文件里有 GBK
          · fileHasCjk     —— 文件里确实有汉字/假名/谚文（即它是一份中日韩文本）
          这两个标记用来裁决"可疑"行（合法 UTF-8 但码点不像中日韩文本）。
          纯西里尔/希腊文的 UTF-8 文件两者都不成立，因此不会被误改。 */
    bool anyCertainGbk = false, fileHasCjk = false;
    {
        size_t i = 0;
        while (i < inLen)
        {
            size_t e = i;
            while (e < inLen && in[e] != '\n') e++;
            bool nonAscii = false;
            int kind = classifyLine(in + i, e - i, &nonAscii);
            if (nonAscii)
            {
                if (kind == LINE_GBK) anyCertainGbk = true;
                else if (kind == LINE_UTF8)
                {
                    // 这一行是干净的中日韩文本 → 文件是中日韩文档
                    size_t j = i;
                    while (j < e)
                    {
                        uint32_t cp;
                        size_t used = utf8Get(in + j, e - j, &cp);
                        if (used == 0) break;
                        if (looksCjk(cp)) { fileHasCjk = true; break; }
                        j += used;
                    }
                }
            }
            i = (e < inLen) ? e + 1 : e;
        }
    }
    const bool preferGbkForAmbiguous = anyCertainGbk || fileHasCjk;

    /* 可疑行裁决时用的临时缓冲。
       懒分配：绝大多数文件（纯 UTF-8 或纯 GBK）根本不会有"可疑行"，
       没必要为了它们先要一块几十 KB 的内存。分配失败也只是退化成按 UTF-8 处理，
       绝不能因此把整份歌词丢掉。 */
    char *scratch = nullptr;
    size_t scratchCap = 0;

    /* 3) 第二遍：逐行转换 */
    size_t i = 0, o = 0;
    size_t gbkLines = 0, textLines = 0;
    const size_t cap = outCap - 1; // 留一个字节给结束符

    while (i < inLen)
    {
        size_t e = i;
        while (e < inLen && in[e] != '\n') e++;
        const uint8_t *p = in + i;
        size_t n = e - i;
        bool nonAscii = false;
        int kind = classifyLine(p, n, &nonAscii);

        size_t w = 0;
        if (kind == LINE_ALL_ASCII)
        {
            w = (n <= cap - o) ? n : (cap - o);
            memcpy(out + o, p, w);
        }
        else if (kind == LINE_GBK)
        {
            w = gbkToUtf8(p, n, out + o, cap - o);
            gbkLines++;
            textLines++;
        }
        else if (kind == LINE_AMBIGUOUS)
        {
            bool useGbk = false;
            if (preferGbkForAmbiguous)
            {
                if (scratch == nullptr)
                {
                    scratchCap = inLen * 3 / 2 + 16;
                    scratch = (char *)lyricAlloc(scratchCap);
                }
                useGbk = (scratch != nullptr) &&
                         gbkLooksLikeChinese(p, n, scratch, scratchCap);
            }
            w = useGbk ? gbkToUtf8(p, n, out + o, cap - o)
                       : sanitizeUtf8(p, n, out + o, cap - o);
            if (useGbk) gbkLines++;
            textLines++;
        }
        else
        {
            w = sanitizeUtf8(p, n, out + o, cap - o);
            textLines++;
        }
        o += w;

        if (o >= cap) break; // 缓冲满，按字符边界截断

        if (e < inLen)
        {
            out[o++] = '\n';
            i = e + 1;
        }
        else
        {
            i = e;
        }
    }
    heap_caps_free(scratch);
    out[o] = 0;

    if (encName)
    {
        if (textLines == 0) *encName = "ASCII";
        else if (gbkLines == 0) *encName = "UTF-8";
        else if (gbkLines == textLines) *encName = "GBK/GB2312";
        else *encName = "混合(UTF-8 + GBK)";
    }
    return o;
}

bool LyricEncoding_RepairLatin1Mojibake(char *buf, size_t cap)
{
    if (buf == nullptr || cap < 2) return false;
    size_t n = strlen(buf);
    if (n == 0) return false;

    /* 第一步：把所有码点还原成原始字节。
       只要出现一个 > U+00FF 的码点，就说明这段文本不是"逐字节展开"的产物，
       直接放弃（这是最强的一道闸门）。 */
    uint8_t *raw = (uint8_t *)lyricAlloc(n + 1);
    if (raw == nullptr) return false;

    size_t rawLen = 0, nonAscii = 0;
    size_t i = 0;
    bool onlyLatin1 = true;
    while (i < n)
    {
        uint32_t cp;
        size_t used = utf8Get((const uint8_t *)buf + i, n - i, &cp);
        if (used == 0) { onlyLatin1 = false; break; }
        if (cp > 0xFF) { onlyLatin1 = false; break; }
        if (cp >= 0x80) nonAscii++;
        raw[rawLen++] = (uint8_t)cp;
        i += used;
    }
    if (!onlyLatin1 || nonAscii < 4)
    {
        heap_caps_free(raw);
        return false;
    }

    /* 第二步：按 GBK 解码还原出的字节流，看结果是不是"通顺的中文" */
    char *decoded = (char *)lyricAlloc(n * 3 + 4);
    if (decoded == nullptr)
    {
        heap_caps_free(raw);
        return false;
    }
    size_t dlen = gbkToUtf8(raw, rawLen, decoded, n * 3 + 3);
    decoded[dlen] = 0;
    heap_caps_free(raw);

    /* 判据：只在**非 ASCII 字符**里算比例 —— 拿全部字符当分母是错的，
       因为 LRC 里到处是时间标签和英文标签（"[00:12.34]"），
       真 GBK 中文歌词的 CJK 占比会被这些 ASCII 稀释到 60% 以下。 */
    size_t j = 0, cjk = 0, bad = 0, nonAsciiOut = 0;
    while (j < dlen)
    {
        uint32_t cp;
        size_t used = utf8Get((const uint8_t *)decoded + j, dlen - j, &cp);
        if (used == 0) break;
        if (cp == '?') bad++;
        else if (cp >= 0x80) { nonAsciiOut++; if (looksCjk(cp)) cjk++; }
        j += used;
    }

    size_t judged = nonAsciiOut + bad;
    bool ok = (judged >= 6) &&
              (bad * 20 <= judged) &&
              (cjk >= 4) &&
              (cjk * 10 >= judged * 6);
    if (ok)
    {
        size_t copyLen = dlen;
        if (copyLen > cap - 1) copyLen = cap - 1;
        memcpy(buf, decoded, copyLen);
        buf[copyLen] = 0;
    }
    heap_caps_free(decoded);
    return ok;
}
