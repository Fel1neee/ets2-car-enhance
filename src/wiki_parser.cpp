#include "wiki_parser.h"
#include "config.h"
#include <windows.h>
#include <winhttp.h>
#include <shellapi.h>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace wiki_parser {

namespace {

CRITICAL_SECTION  g_wikiCs{};
bool              g_wikiCsInit = false;
WikiResult        g_lastRes{};
std::atomic<bool> g_busy{false};
std::atomic<bool> g_stop{false};
std::atomic<uint32_t> g_reqSeq{0};
HANDLE            g_thread = nullptr;

struct JobArgs {
    uint32_t seq;
    char     raw[128];
    char     slug[96];
    bool     autoApply;
};

void ensure_cs() {
    if (!g_wikiCsInit) {
        InitializeCriticalSection(&g_wikiCs);
        g_wikiCsInit = true;
    }
}

bool contains_word_ci(const std::string& hay, const char* word) {
    if (!word || !word[0]) return false;
    size_t wlen = std::strlen(word);
    size_t pos = 0;
    while ((pos = hay.find(word, pos)) != std::string::npos) {
        bool leftOk  = (pos == 0) || !std::isalnum(static_cast<unsigned char>(hay[pos - 1]));
        bool rightOk = (pos + wlen >= hay.size()) || !std::isalnum(static_cast<unsigned char>(hay[pos + wlen]));
        if (leftOk && rightOk) return true;
        pos += wlen;
    }
    return false;
}

std::string to_lower_ascii(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (static_cast<unsigned char>(c) < 128)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string url_encode_utf8(const char* s) {
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    if (!s) return out;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p; ++p) {
        unsigned char c = *p;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else if (c == ' ') {
            out.push_back('+');
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        }
    }
    return out;
}

bool winhttp_get_https(const wchar_t* host, const std::wstring& path, std::string& outBody) {
    outBody.clear();
    HINTERNET hSess = WinHttpOpen(
        L"ets2-car-enhance/3.0 (https://github.com/Fel1neee/ets2-car-enhance)",
        WINHTTP_ACCESS_TYPE_NO_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (!hSess) return false;
    WinHttpSetTimeouts(hSess, 1200, 1200, 1200, 1200);

    bool ok = false;
    HINTERNET hConn = WinHttpConnect(hSess, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (hConn && !g_stop.load(std::memory_order_relaxed)) {
        HINTERNET hReq = WinHttpOpenRequest(
            hConn, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (hReq && !g_stop.load(std::memory_order_relaxed)) {
            const wchar_t* hdr = L"User-Agent: ets2-car-enhance/3.0\r\nAccept: application/json\r\n";
            if (WinHttpSendRequest(hReq, hdr, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                !g_stop.load(std::memory_order_relaxed) &&
                WinHttpReceiveResponse(hReq, nullptr))
            {
                DWORD status = 0, sz = sizeof(status);
                WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
                if (status == 200) {
                    DWORD avail = 0;
                    char buf[4096];
                    while (!g_stop.load(std::memory_order_relaxed) &&
                           WinHttpQueryDataAvailable(hReq, &avail) && avail > 0 && outBody.size() < 262144)
                    {
                        DWORD toRead = avail < sizeof(buf) ? avail : sizeof(buf);
                        DWORD got = 0;
                        if (!WinHttpReadData(hReq, buf, toRead, &got) || got == 0) break;
                        outBody.append(buf, got);
                    }
                    ok = !outBody.empty();
                }
            }
            WinHttpCloseHandle(hReq);
        }
        WinHttpCloseHandle(hConn);
    }
    WinHttpCloseHandle(hSess);
    return ok;
}

bool hex4_to_u32(const char* p, uint32_t& out) {
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) {
        unsigned char c = static_cast<unsigned char>(p[i]);
        v <<= 4;
        if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(10 + (c - 'a'));
        else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(10 + (c - 'A'));
        else return false;
    }
    out = v;
    return true;
}

void append_utf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

// Extract first JSON string value for a given key (unescaping \n, \", \\, \uXXXX)
bool extract_json_str(const std::string& json, const char* key, size_t startAt, std::string& outVal, size_t* outEnd = nullptr) {
    std::string pat = std::string("\"") + key + "\"";
    size_t pos = json.find(pat, startAt);
    if (pos == std::string::npos) return false;
    pos += pat.size();
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == ':')) ++pos;
    if (pos >= json.size() || json[pos] != '"') return false;
    ++pos;
    outVal.clear();
    while (pos < json.size()) {
        char c = json[pos++];
        if (c == '"') {
            if (outEnd) *outEnd = pos;
            return true;
        }
        if (c == '\\' && pos < json.size()) {
            char n = json[pos++];
            if (n == 'n') outVal.push_back('\n');
            else if (n == 'r') outVal.push_back(' ');
            else if (n == 't') outVal.push_back(' ');
            else if (n == 'u' && pos + 4 <= json.size()) {
                uint32_t cp = 0;
                if (hex4_to_u32(json.data() + pos, cp)) {
                    pos += 4;
                    if (cp >= 0xD800u && cp <= 0xDBFFu && pos + 6 <= json.size() &&
                        json[pos] == '\\' && json[pos + 1] == 'u')
                    {
                        uint32_t lowCp = 0;
                        if (hex4_to_u32(json.data() + pos + 2, lowCp) && lowCp >= 0xDC00u && lowCp <= 0xDFFFu) {
                            cp = 0x10000u + (((cp - 0xD800u) << 10) | (lowCp - 0xDC00u));
                            pos += 6;
                        }
                    }
                    append_utf8(outVal, cp);
                } else {
                    outVal.push_back(n);
                }
            } else outVal.push_back(n);
        } else {
            outVal.push_back(c);
        }
    }
    return false;
}

float parse_first_float_in_range(const std::string& text, float minV, float maxV) {
    for (size_t i = 0; i < text.size(); ++i) {
        if (std::isdigit(static_cast<unsigned char>(text[i]))) {
            // Collect digits and dot/comma (handling 1,420 kg vs 0.31)
            std::string num;
            size_t j = i;
            bool seenDot = false;
            while (j < text.size()) {
                char ch = text[j];
                if (std::isdigit(static_cast<unsigned char>(ch))) {
                    num.push_back(ch);
                } else if (ch == '.' && !seenDot) {
                    num.push_back('.');
                    seenDot = true;
                } else if (ch == ',' && j + 3 < text.size() &&
                           std::isdigit(static_cast<unsigned char>(text[j + 1])) &&
                           std::isdigit(static_cast<unsigned char>(text[j + 2])) &&
                           std::isdigit(static_cast<unsigned char>(text[j + 3]))) {
                    // thousands separator
                } else {
                    break;
                }
                ++j;
            }
            if (!num.empty()) {
                float v = static_cast<float>(std::atof(num.c_str()));
                if (v >= minV && v <= maxV) return v;
            }
            i = j;
        }
    }
    return 0.0f;
}

std::string fold_accents_lower(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 128) {
            out.push_back(static_cast<char>(std::tolower(c)));
        } else if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char n = static_cast<unsigned char>(s[++i]);
            if (n >= 0x80 && n <= 0x85) out.push_back('a');
            else if (n >= 0xA0 && n <= 0xA5) out.push_back('a');
            else if (n == 0x87 || n == 0xA7) out.push_back('c');
            else if ((n >= 0x88 && n <= 0x8B) || (n >= 0xA8 && n <= 0xAB)) out.push_back('e');
            else if ((n >= 0x8C && n <= 0x8F) || (n >= 0xAC && n <= 0xAF)) out.push_back('i');
            else if (n == 0x91 || n == 0xB1) out.push_back('n');
            else if ((n >= 0x92 && n <= 0x96) || n == 0x98 || (n >= 0xB2 && n <= 0xB6) || n == 0xB8) out.push_back('o');
            else if ((n >= 0x99 && n <= 0x9C) || (n >= 0xB9 && n <= 0xBC)) out.push_back('u');
            else out.push_back(' ');
        } else if (c == 0xE2 && i + 2 < s.size() &&
                   static_cast<unsigned char>(s[i + 1]) == 0x80 &&
                   (static_cast<unsigned char>(s[i + 2]) == 0x93 || static_cast<unsigned char>(s[i + 2]) == 0x94))
        {
            out.push_back('-');
            i += 2;
        } else {
            out.push_back(' ');
        }
    }
    return out;
}

bool parse_year_tok(const std::string& low, int& outYr) {
    if (low.size() != 4) return false;
    for (char c : low) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    }
    int yr = std::atoi(low.c_str());
    if (yr >= 1960 && yr <= 2035) {
        outYr = yr;
        return true;
    }
    return false;
}

bool is_gen_code_token(const std::string& low) {
    if (low.size() < 2 || low.size() > 6) return false;
    auto is_d = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
    if (low.size() >= 3 && low[0] == 'm' && low[1] == 'k' && is_d(low[2])) return true;
    if ((low[0] == 'c' || low[0] == 'b') && low.size() == 2 && is_d(low[1])) return true;
    if ((low[0] == 'e' || low[0] == 'f' || low[0] == 'g' || low[0] == 'r') &&
        low.size() == 3 && is_d(low[1]) && is_d(low[2])) return true;
    if ((low[0] == 'w' || low[0] == 's' || low[0] == 'a') &&
        low.size() >= 3 && low.size() <= 4 && is_d(low[1]) && is_d(low[2])) return true;
    if (low.rfind("lp", 0) == 0 && low.size() >= 5 && is_d(low[2]) && is_d(low[3]) && is_d(low[4])) return true;
    static const char* kKnownGen[] = {
        "930", "964", "981", "982", "987", "991", "992", "993", "996", "997",
        "8p", "8v", "8y", "fk8", "fl5", "ek9", "ep3", "fn2", "dc2", "dc5", "ap1", "ap2", "gr86", "zn6"
    };
    for (const char* k : kKnownGen) {
        if (low == k) return true;
    }
    return false;
}

std::vector<std::string> split_alnum_tokens(const std::string& norm) {
    std::vector<std::string> toks;
    size_t i = 0;
    while (i < norm.size()) {
        while (i < norm.size() && !std::isalnum(static_cast<unsigned char>(norm[i]))) ++i;
        if (i >= norm.size()) break;
        size_t j = i;
        while (j < norm.size() && std::isalnum(static_cast<unsigned char>(norm[j]))) ++j;
        toks.push_back(norm.substr(i, j - i));
        i = j;
    }
    return toks;
}

bool snippet_covers_year(const std::string& normText, int year) {
    if (year <= 0) return false;
    char ybuf[8];
    std::snprintf(ybuf, sizeof(ybuf), "%d", year);
    if (contains_word_ci(normText, ybuf)) return true;

    for (size_t i = 0; i + 4 < normText.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(normText[i]))) continue;
        if (i > 0 && std::isdigit(static_cast<unsigned char>(normText[i - 1]))) continue;
        if (i + 4 > normText.size()) break;
        int y1 = 0;
        if (!parse_year_tok(normText.substr(i, 4), y1)) continue;
        size_t p = i + 4;
        while (p < normText.size() && normText[p] == ' ') ++p;
        if (p < normText.size() && normText[p] == '-') {
            ++p;
            while (p < normText.size() && normText[p] == ' ') ++p;
            int y2 = 0;
            if (p + 4 <= normText.size() && parse_year_tok(normText.substr(p, 4), y2)) {
                if (year >= y1 && year <= y2) return true;
            } else if (normText.compare(p, 7, "present") == 0) {
                if (year >= y1 && year <= 2035) return true;
            }
        }
    }
    return false;
}

float parse_weight_kg(const std::string& wt) {
    for (size_t i = 0; i < wt.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(wt[i]))) continue;
        std::string num;
        size_t j = i;
        bool seenDot = false;
        while (j < wt.size()) {
            char ch = wt[j];
            if (std::isdigit(static_cast<unsigned char>(ch))) {
                num.push_back(ch);
            } else if (ch == '.' && !seenDot) {
                num.push_back('.');
                seenDot = true;
            } else if (ch == ',' && j + 3 < wt.size() &&
                       std::isdigit(static_cast<unsigned char>(wt[j + 1])) &&
                       std::isdigit(static_cast<unsigned char>(wt[j + 2])) &&
                       std::isdigit(static_cast<unsigned char>(wt[j + 3]))) {
            } else {
                break;
            }
            ++j;
        }
        if (!num.empty()) {
            float v = static_cast<float>(std::atof(num.c_str()));
            size_t u = j;
            while (u < wt.size() && (wt[u] == ' ' || wt[u] == '-' || wt[u] == '|' ||
                   std::isdigit(static_cast<unsigned char>(wt[u])) || wt[u] == ','))
            {
                ++u;
            }
            if (wt.compare(u, 2, "kg") == 0 && v >= 650.0f && v <= 3500.0f) return v;
            if (wt.compare(u, 2, "lb") == 0 && v >= 1400.0f && v <= 8500.0f) {
                float kg = v * 0.45359237f;
                if (kg >= 650.0f && kg <= 3800.0f) return kg;
            }
        }
        i = j;
    }
    return parse_first_float_in_range(wt, 650.0f, 3500.0f);
}

std::vector<std::string> extract_infobox_blocks(const std::string& lowWiki) {
    std::vector<std::string> blocks;
    size_t searchPos = 0;
    while (blocks.size() < 16) {
        size_t start = lowWiki.find("{{infobox", searchPos);
        if (start == std::string::npos) break;
        size_t end = start + 2;
        int depth = 1;
        size_t limit = std::min(lowWiki.size(), start + 8000);
        while (end + 1 < limit && depth > 0) {
            if (lowWiki[end] == '{' && lowWiki[end + 1] == '{') {
                ++depth;
                end += 2;
            } else if (lowWiki[end] == '}' && lowWiki[end + 1] == '}') {
                --depth;
                end += 2;
            } else {
                ++end;
            }
        }
        blocks.push_back(lowWiki.substr(start, end - start));
        searchPos = (end > start) ? end : (start + 9);
    }
    return blocks;
}

std::string find_infobox_field(const std::string& infoboxLow, const char* keyPat) {
    if (infoboxLow.empty() || !keyPat || !keyPat[0]) return {};
    size_t keyLen = std::strlen(keyPat);
    size_t pos = 0;
    while (pos < infoboxLow.size()) {
        size_t nl = infoboxLow.find('\n', pos);
        size_t lineEnd = (nl == std::string::npos) ? infoboxLow.size() : nl;
        size_t i = pos;
        while (i < lineEnd && (infoboxLow[i] == ' ' || infoboxLow[i] == '\t')) ++i;
        if (i < lineEnd && infoboxLow[i] == '|') {
            ++i;
            while (i < lineEnd && (infoboxLow[i] == ' ' || infoboxLow[i] == '\t')) ++i;
            if (i + keyLen <= lineEnd && infoboxLow.compare(i, keyLen, keyPat) == 0) {
                size_t k = i + keyLen;
                while (k < lineEnd && (infoboxLow[k] == ' ' || infoboxLow[k] == '\t')) ++k;
                if (k < lineEnd && infoboxLow[k] == '=') {
                    // Collect full field including multi-line templates like {{ubl\n| 3-door hatchback ...}}
                    std::string val;
                    int tplDepth = 0;
                    size_t scan = i;
                    size_t cap = std::min(infoboxLow.size(), i + 700);
                    while (scan < cap) {
                        size_t lEnd = infoboxLow.find('\n', scan);
                        if (lEnd == std::string::npos || lEnd > cap) lEnd = cap;
                        if (scan > i) {
                            size_t t = scan;
                            while (t < lEnd && (infoboxLow[t] == ' ' || infoboxLow[t] == '\t')) ++t;
                            if (tplDepth <= 0 && t < lEnd && (infoboxLow[t] == '|' || (infoboxLow[t] == '}' && t + 1 < lEnd && infoboxLow[t + 1] == '}'))) {
                                break;
                            }
                            val.push_back(' ');
                        }
                        for (size_t p = scan; p < lEnd; ++p) {
                            char ch = infoboxLow[p];
                            val.push_back(ch);
                            if (ch == '{' && p + 1 < lEnd && infoboxLow[p + 1] == '{') { ++tplDepth; ++p; val.push_back('{'); }
                            else if (ch == '}' && p + 1 < lEnd && infoboxLow[p + 1] == '}') { if (tplDepth > 0) --tplDepth; ++p; val.push_back('}'); }
                        }
                        if (lEnd >= cap) break;
                        scan = lEnd + 1;
                    }
                    return val;
                }
            }
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return {};
}

void parse_single_infobox(const std::string& ib, const std::string& lowQuery, WikiResult& res) {
    bool preferFwdTrim =
        contains_word_ci(lowQuery, "gti") || contains_word_ci(lowQuery, "gtd") ||
        contains_word_ci(lowQuery, "gte") || contains_word_ci(lowQuery, "opc") ||
        contains_word_ci(lowQuery, "vrs") || contains_word_ci(lowQuery, "st") ||
        lowQuery.find("type r") != std::string::npos || lowQuery.find("type-r") != std::string::npos ||
        lowQuery.find("i30 n") != std::string::npos || lowQuery.find("megane rs") != std::string::npos;

    bool preferRwdTrim =
        lowQuery.find("lp 580") != std::string::npos || lowQuery.find("lp580") != std::string::npos ||
        lowQuery.find("lp_580") != std::string::npos || lowQuery.find("580-2") != std::string::npos ||
        lowQuery.find("610-2") != std::string::npos || lowQuery.find("620-2") != std::string::npos ||
        contains_word_ci(lowQuery, "rwd") || contains_word_ci(lowQuery, "tecnica") ||
        contains_word_ci(lowQuery, "sto") || contains_word_ci(lowQuery, "gt2") ||
        contains_word_ci(lowQuery, "hellcat") || contains_word_ci(lowQuery, "demon") ||
        contains_word_ci(lowQuery, "gt350") || contains_word_ci(lowQuery, "gt500");

    bool queryRequestsAwd =
        contains_word_ci(lowQuery, "awd") || contains_word_ci(lowQuery, "4wd") ||
        contains_word_ci(lowQuery, "4x4") || contains_word_ci(lowQuery, "4motion") ||
        contains_word_ci(lowQuery, "quattro") || contains_word_ci(lowQuery, "xdrive") ||
        contains_word_ci(lowQuery, "4matic") || contains_word_ci(lowQuery, "r32") ||
        contains_word_ci(lowQuery, "sti") || contains_word_ci(lowQuery, "wrx") ||
        contains_word_ci(lowQuery, "evo") || contains_word_ci(lowQuery, "gtr") ||
        lowQuery.find("golf r") != std::string::npos || lowQuery.find("focus rs") != std::string::npos ||
        lowQuery.find("turbo s") != std::string::npos || lowQuery.find("gt-r") != std::string::npos ||
        lowQuery.find("lp610") != std::string::npos || lowQuery.find("lp 610") != std::string::npos ||
        lowQuery.find("lp640") != std::string::npos || lowQuery.find("lp 640") != std::string::npos ||
        contains_word_ci(lowQuery, "performante") || contains_word_ci(lowQuery, "sterrato");

    bool modIsStrictFwd = g_tel.mod_strict_fwd.load(std::memory_order_relaxed);
    bool modIsStrictRwd = g_tel.mod_strict_rwd.load(std::memory_order_relaxed);

    // 1. Drivetrain layout (strictly inside infobox, preserving verified mod FWD/RWD unless opposite trim explicit)
    if (!res.has_drive || !res.has_front_weight) {
        std::string layout = find_infobox_field(ib, "layout");
        if (!layout.empty()) {
            bool hasAwd = contains_word_ci(layout, "awd") || contains_word_ci(layout, "4wd") ||
                          layout.find("all-wheel") != std::string::npos || layout.find("four-wheel") != std::string::npos ||
                          layout.find("quattro") != std::string::npos || layout.find("xdrive") != std::string::npos ||
                          layout.find("4matic") != std::string::npos || layout.find("4motion") != std::string::npos;
            bool hasFwd = contains_word_ci(layout, "ff") || layout.find("front-wheel") != std::string::npos ||
                          layout.find("front-engine, front-wheel") != std::string::npos || contains_word_ci(layout, "fwd");
            bool hasRwd = contains_word_ci(layout, "fr") || contains_word_ci(layout, "mr") ||
                          contains_word_ci(layout, "rmr") || contains_word_ci(layout, "rr") ||
                          layout.find("rear-wheel") != std::string::npos || contains_word_ci(layout, "rwd");

            if (!res.has_drive) {
                if (preferFwdTrim && hasFwd) {
                    res.drive = DriveType::FWD;
                    res.has_drive = true;
                } else if (preferRwdTrim && hasRwd) {
                    res.drive = DriveType::RWD;
                    res.has_drive = true;
                } else if (modIsStrictFwd && hasFwd && !queryRequestsAwd) {
                    res.drive = DriveType::FWD;
                    res.has_drive = true;
                } else if (modIsStrictRwd && hasRwd && !queryRequestsAwd) {
                    res.drive = DriveType::RWD;
                    res.has_drive = true;
                } else if (hasAwd && !((modIsStrictFwd || modIsStrictRwd) && !queryRequestsAwd)) {
                    res.drive = DriveType::AWD;
                    res.has_drive = true;
                } else if (hasFwd) {
                    res.drive = DriveType::FWD;
                    res.has_drive = true;
                } else if (hasRwd) {
                    res.drive = DriveType::RWD;
                    res.has_drive = true;
                }
            }
            // Static front/rear weight estimate ONLY when engine placement matched
            if (!res.has_front_weight) {
                bool hasMidEng   = contains_word_ci(layout, "mr") || contains_word_ci(layout, "rmr") ||
                                   layout.find("mid-engine") != std::string::npos;
                bool hasRearEng  = contains_word_ci(layout, "rr") || layout.find("rear-engine") != std::string::npos;
                bool hasFrontEng = contains_word_ci(layout, "fr") || contains_word_ci(layout, "ff") ||
                                   layout.find("front-engine") != std::string::npos ||
                                   layout.find("front engine") != std::string::npos;
                bool preferLateMid = contains_word_ci(lowQuery, "c8");
                if (!preferLateMid) {
                    for (int yr = 2020; yr <= 2035; ++yr) {
                        char ybuf[8];
                        std::snprintf(ybuf, sizeof(ybuf), "%d", yr);
                        if (lowQuery.find(ybuf) != std::string::npos) { preferLateMid = true; break; }
                    }
                }

                if (preferFwdTrim && hasFwd) {
                    res.front_weight_pct = 60.0f;
                    res.has_front_weight = true;
                } else if (hasMidEng && (!hasFrontEng || preferLateMid)) {
                    res.front_weight_pct = 43.0f;
                    res.has_front_weight = true;
                } else if (hasRearEng && (!hasFrontEng || preferLateMid)) {
                    res.front_weight_pct = 39.0f;
                    res.has_front_weight = true;
                } else if (hasFwd) {
                    res.front_weight_pct = 59.0f;
                    res.has_front_weight = true;
                } else if (res.has_drive) {
                    res.front_weight_pct = 52.0f;
                    res.has_front_weight = true;
                }
            }
        }
    }

    // 2. Body style & Class (support both "body_style" and "body style" in {{Infobox automobile}})
    if (!res.has_body_shape) {
        std::string body = find_infobox_field(ib, "body_style") + " " +
                           find_infobox_field(ib, "body style") + " " +
                           find_infobox_field(ib, "class");
        if (!body.empty()) {
            if (body.find("supercar") != std::string::npos || body.find("sports car") != std::string::npos ||
                body.find("hypercar") != std::string::npos || body.find("berlinetta") != std::string::npos ||
                body.find("spyder") != std::string::npos) {
                res.body_shape = BodyShape::Supercar;
                res.has_body_shape = true;
            } else if (body.find("suv") != std::string::npos || body.find("crossover") != std::string::npos ||
                       body.find("pickup") != std::string::npos || body.find("van") != std::string::npos ||
                       body.find("off-road") != std::string::npos) {
                res.body_shape = BodyShape::ClassicSUV;
                res.has_body_shape = true;
            } else if (body.find("hatchback") != std::string::npos || body.find("coupe") != std::string::npos ||
                       body.find("coup") != std::string::npos || body.find("fastback") != std::string::npos ||
                       body.find("shooting brake") != std::string::npos) {
                res.body_shape = BodyShape::HatchCoupe;
                res.has_body_shape = true;
            } else if (body.find("sedan") != std::string::npos || body.find("saloon") != std::string::npos ||
                       body.find("wagon") != std::string::npos || body.find("estate") != std::string::npos ||
                       body.find("limousine") != std::string::npos || body.find("roadster") != std::string::npos ||
                       body.find("convertible") != std::string::npos) {
                res.body_shape = BodyShape::Sedan;
                res.has_body_shape = true;
            }
        }
    }

    // 3. Curb weight (kg or lb via {{convert|...|lb|kg}}) strictly inside infobox
    if (!res.has_weight) {
        std::string wt = find_infobox_field(ib, "weight");
        if (wt.empty()) wt = find_infobox_field(ib, "curb_weight");
        if (!wt.empty()) {
            float kg = parse_weight_kg(wt);
            if (kg > 600.0f) {
                res.weight_kg = kg;
                res.has_weight = true;
            }
        }
    }

    // 4. Drag coefficient Cd (infobox fields + block patterns)
    if (!res.has_cd) {
        std::string cdLine = find_infobox_field(ib, "drag_coefficient");
        if (cdLine.empty()) cdLine = find_infobox_field(ib, "drag coefficient");
        if (cdLine.empty()) cdLine = find_infobox_field(ib, "cd");
        if (cdLine.empty()) {
            const char* cdPats[] = { "<sub>d</sub>", "{{cd|", "drag coefficient", "c_d =" };
            for (const char* pat : cdPats) {
                size_t cdPos = ib.find(pat);
                if (cdPos != std::string::npos) {
                    cdLine = ib.substr(cdPos, (ib.size() - cdPos < 100) ? (ib.size() - cdPos) : 100);
                    break;
                }
            }
        }
        if (!cdLine.empty()) {
            float cdVal = parse_first_float_in_range(cdLine, 0.19f, 0.65f);
            if (cdVal > 0.18f) {
                res.cd = cdVal;
                res.has_cd = true;
            }
        }
    }
}

void parse_car_infobox(const std::string& rawWikitext, const std::string& lowQuery, WikiResult& res) {
    std::string low = fold_accents_lower(rawWikitext);
    std::vector<std::string> blocks = extract_infobox_blocks(low);

    std::vector<std::string> qToks = split_alnum_tokens(fold_accents_lower(lowQuery));
    int qYear = 0;
    std::vector<std::string> genToks;
    for (const auto& t : qToks) {
        int yr = 0;
        if (qYear == 0 && parse_year_tok(t, yr)) qYear = yr;
        if (is_gen_code_token(t)) genToks.push_back(t);
    }

    // Parse infoboxes matching a requested generation/year FIRST (e.g. G90 in BMW M5, C8 in Corvette)
    std::vector<bool> parsed(blocks.size(), false);
    if (qYear > 0 || !genToks.empty()) {
        for (size_t i = 0; i < blocks.size(); ++i) {
            std::string head = blocks[i].substr(0, std::min<size_t>(blocks[i].size(), 600));
            bool match = false;
            for (const auto& gt : genToks) {
                if (contains_word_ci(head, gt.c_str())) { match = true; break; }
            }
            if (!match && qYear > 0 && snippet_covers_year(head, qYear)) match = true;
            if (match) {
                parse_single_infobox(blocks[i], lowQuery, res);
                parsed[i] = true;
            }
        }
    }
    for (size_t i = 0; i < blocks.size(); ++i) {
        if (!parsed[i]) parse_single_infobox(blocks[i], lowQuery, res);
    }

    // Full-article prose fallback for Cd if none of the infoboxes contained it
    if (!res.has_cd) {
        const char* cdPats[] = { "<sub>d</sub>", "{{cd|", "drag coefficient", "c_d =" };
        for (const char* pat : cdPats) {
            size_t cdPos = low.find(pat);
            if (cdPos != std::string::npos) {
                std::string cdLine = low.substr(cdPos, (low.size() - cdPos < 100) ? (low.size() - cdPos) : 100);
                float cdVal = parse_first_float_in_range(cdLine, 0.19f, 0.65f);
                if (cdVal > 0.18f) {
                    res.cd = cdVal;
                    res.has_cd = true;
                }
                break;
            }
        }
    }
}

bool query_wikipedia_title_for(const std::string& cleanQ, std::string& outTitle) {
    if (cleanQ.empty()) return false;
    std::string enc = url_encode_utf8((cleanQ + " car").c_str());
    std::wstring path = L"/w/api.php?action=query&list=search&srlimit=5&format=json&srsearch=";
    for (char c : enc) path.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));

    std::string json;
    if (!winhttp_get_https(L"en.wikipedia.org", path, json)) return false;

    size_t searchPos = json.find("\"search\"");
    if (searchPos == std::string::npos) return false;

    struct WikiHit {
        std::string title;
        std::string snippet;
    };
    std::vector<WikiHit> hits;
    size_t cur = searchPos;
    for (int i = 0; i < 5; ++i) {
        WikiHit h;
        size_t nxt = cur;
        if (!extract_json_str(json, "title", cur, h.title, &nxt)) break;
        size_t nextTitlePos = json.find("\"title\"", nxt);
        size_t snPos = json.find("\"snippet\"", nxt);
        if (snPos != std::string::npos && (nextTitlePos == std::string::npos || snPos < nextTitlePos)) {
            extract_json_str(json, "snippet", nxt, h.snippet, nullptr);
        }
        hits.push_back(std::move(h));
        cur = nxt;
    }
    if (hits.empty()) return false;

    std::string lowQ = fold_accents_lower(cleanQ);
    std::vector<std::string> qToks = split_alnum_tokens(lowQ);
    int qYear = 0;
    std::vector<std::string> genToks;
    std::vector<std::string> coreToks;
    for (const auto& qt : qToks) {
        int yr = 0;
        if (parse_year_tok(qt, yr)) {
            if (qYear == 0) qYear = yr;
        } else if (is_gen_code_token(qt)) {
            genToks.push_back(qt);
        } else if (qt.size() >= 2) {
            coreToks.push_back(qt);
        }
    }
    bool wantSpecificGen = (qYear > 0 || !genToks.empty());

    auto is_component_article = [&](const std::string& lt) {
        const char* skip[] = { "engine", "transmission", "gearbox", "platform", "chassis" };
        for (const char* kw : skip) {
            if (contains_word_ci(lt, kw) && !contains_word_ci(lowQ, kw)) return true;
        }
        return false;
    };
    auto is_motorsport_article = [&](const std::string& lt) {
        const char* race[] = { "gt3", "gt4", "gte", "gtp", "supercup", "cup", "nascar", "formula", "dtm", "wrc", "rally" };
        for (const char* kw : race) {
            if (contains_word_ci(lt, kw) && !contains_word_ci(lowQ, kw)) return true;
        }
        if ((lt.find(".r") != std::string::npos) && (lowQ.find(".r") == std::string::npos)) return true;
        return false;
    };

    int bestScore = -100000;
    size_t bestIdx = 0;
    for (size_t i = 0; i < hits.size(); ++i) {
        std::string lt = fold_accents_lower(hits[i].title);
        std::string ls = fold_accents_lower(hits[i].snippet);
        int score = 10 - static_cast<int>(i) * 2;

        if (is_component_article(lt)) score -= 1000;
        if (is_motorsport_article(lt)) score -= 400;

        size_t coreTitleHits = 0;
        for (const auto& ct : coreToks) {
            if (contains_word_ci(lt, ct.c_str())) {
                score += 60;
                ++coreTitleHits;
            } else {
                score -= 45;
                if (contains_word_ci(ls, ct.c_str())) score += 10;
            }
        }
        if (!coreToks.empty() && coreTitleHits == coreToks.size()) score += 80;

        for (const auto& gt : genToks) {
            if (contains_word_ci(lt, gt.c_str())) score += 80;
            else if (contains_word_ci(ls, gt.c_str())) score += 12;
        }
        if (qYear > 0) {
            char ybuf[8];
            std::snprintf(ybuf, sizeof(ybuf), "%d", qYear);
            if (contains_word_ci(lt, ybuf)) score += 70;
            else if (snippet_covers_year(lt + " " + ls, qYear)) score += 45;
        }
        bool hasQualifier = (lt.find('(') != std::string::npos || lt.find("mk") != std::string::npos);
        if (wantSpecificGen && hasQualifier) score += 25;

        if (score > bestScore) {
            bestScore = score;
            bestIdx = i;
        }
    }

    outTitle = hits[bestIdx].title;
    return true;
}

bool fetch_wikipedia_wikitext(const std::string& title, std::string& outText) {
    std::string enc = url_encode_utf8(title.c_str());
    std::wstring path = L"/w/api.php?action=query&redirects=1&prop=revisions&rvprop=content&rvslots=main&format=json&titles=";
    for (char c : enc) path.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));

    std::string json;
    if (!winhttp_get_https(L"en.wikipedia.org", path, json)) return false;
    size_t revPos = json.find("\"revisions\"");
    if (revPos == std::string::npos) return false;
    return extract_json_str(json, "*", revPos, outText) || extract_json_str(json, "content", revPos, outText);
}

struct CarRegistryEntry {
    const char* brand;
    const char* model;
    const char* gen;
    BodyShape   body;
    DriveType   drive;
    float       cd;
    float       frontWt;
    float       weightKg;
};

static const CarRegistryEntry kCarRegistry[] = {
    { "chevrolet", "corvette", "c8 2020 2021 2022 2023 2024 stingray z06 zr1", BodyShape::Supercar, DriveType::RWD, 0.32f, 41.0f, 1530.0f },
    { "chevrolet", "corvette", "c7 c6 c5 2014 2015 2016 2017 2018 2019", BodyShape::Supercar, DriveType::RWD, 0.29f, 51.0f, 1496.0f },
    { "chevrolet", "camaro", "ss zl1 z28 2016 2017 2018 2019", BodyShape::HatchCoupe, DriveType::RWD, 0.34f, 54.0f, 1685.0f },
    { "lamborghini", "huracan", "lp580 lp 580 580-2 rwd tecnica sto", BodyShape::Supercar, DriveType::RWD, 0.32f, 40.0f, 1389.0f },
    { "lamborghini", "huracan", "lp610 lp 610 lp640 610-4 640-4 performante evo sterrato awd", BodyShape::Supercar, DriveType::AWD, 0.39f, 42.0f, 1422.0f },
    { "lamborghini", "aventador", "sv svj lp700 lp750 s", BodyShape::Supercar, DriveType::AWD, 0.36f, 43.0f, 1731.0f },
    { "lamborghini", "urus", "performante s", BodyShape::ClassicSUV, DriveType::AWD, 0.34f, 53.0f, 2200.0f },
    { "volkswagen", "golf", "mk7 gti clubsport tcr", BodyShape::HatchCoupe, DriveType::FWD, 0.31f, 60.0f, 1350.0f },
    { "volkswagen", "golf", "mk7 r awd 4motion", BodyShape::HatchCoupe, DriveType::AWD, 0.31f, 58.0f, 1476.0f },
    { "volkswagen", "golf", "mk8 gti", BodyShape::HatchCoupe, DriveType::FWD, 0.28f, 60.0f, 1440.0f },
    { "volkswagen", "golf", "mk8 r", BodyShape::HatchCoupe, DriveType::AWD, 0.29f, 58.0f, 1550.0f },
    { "volkswagen", "golf", "mk5 mk6 gti", BodyShape::HatchCoupe, DriveType::FWD, 0.31f, 60.0f, 1336.0f },
    { "bmw", "m5", "g90 g99 2024 2025", BodyShape::Sedan, DriveType::AWD, 0.27f, 53.0f, 2510.0f },
    { "bmw", "m8", "f91 f92 f93 competition coupe gran coupe cabrio", BodyShape::HatchCoupe, DriveType::AWD, 0.33f, 52.0f, 1920.0f },
    { "bmw", "m5", "f90 cs 2018 2019 2020 2021 2022 2023", BodyShape::Sedan, DriveType::AWD, 0.27f, 54.0f, 1982.0f },
    { "bmw", "m5", "f10 e60 e39 e34", BodyShape::Sedan, DriveType::RWD, 0.28f, 52.0f, 1870.0f },
    { "bmw", "m3", "g80 touring competition", BodyShape::Sedan, DriveType::AWD, 0.31f, 52.0f, 1780.0f },
    { "bmw", "m3", "f80 e92 e90 e46 cs", BodyShape::Sedan, DriveType::RWD, 0.31f, 51.0f, 1570.0f },
    { "bmw", "m4", "f82 g82 competition csl", BodyShape::HatchCoupe, DriveType::RWD, 0.32f, 52.0f, 1725.0f },
    { "bmw", "m2", "f87 g87 competition cs", BodyShape::HatchCoupe, DriveType::RWD, 0.33f, 52.0f, 1700.0f },
    { "dodge", "challenger", "hellcat demon redeye srt scat pack 2008 2015 2018 2020", BodyShape::HatchCoupe, DriveType::RWD, 0.36f, 55.0f, 2018.0f },
    { "dodge", "charger", "hellcat srt scat pack 2015 2020", BodyShape::Sedan, DriveType::RWD, 0.33f, 54.0f, 2075.0f },
    { "dodge", "viper", "acr gts srt10", BodyShape::Supercar, DriveType::RWD, 0.36f, 49.0f, 1530.0f },
    { "ford", "mustang", "gt s550 s650 gt500 gt350 dark horse", BodyShape::HatchCoupe, DriveType::RWD, 0.33f, 54.0f, 1750.0f },
    { "ford", "focus", "rs mk3", BodyShape::HatchCoupe, DriveType::AWD, 0.35f, 59.0f, 1599.0f },
    { "ford", "focus", "st mk3 mk4", BodyShape::HatchCoupe, DriveType::FWD, 0.32f, 61.0f, 1437.0f },
    { "porsche", "911", "992 991 turbo s carrera 4s awd", BodyShape::Supercar, DriveType::AWD, 0.33f, 39.0f, 1640.0f },
    { "porsche", "911", "gt3 gt2 rs 992 991 carrera", BodyShape::Supercar, DriveType::RWD, 0.34f, 39.0f, 1435.0f },
    { "porsche", "cayman", "718 gt4 981 982 gts", BodyShape::Supercar, DriveType::RWD, 0.30f, 45.0f, 1420.0f },
    { "porsche", "panamera", "turbo gts 4s", BodyShape::Sedan, DriveType::AWD, 0.29f, 51.0f, 2050.0f },
    { "porsche", "cayenne", "turbo gts coupe", BodyShape::ClassicSUV, DriveType::AWD, 0.35f, 53.0f, 2245.0f },
    { "mercedes-benz", "c63", "w204 w205 amg s", BodyShape::Sedan, DriveType::RWD, 0.31f, 54.0f, 1730.0f },
    { "mercedes-benz", "e63", "w212 w213 amg s 4matic", BodyShape::Sedan, DriveType::AWD, 0.29f, 54.0f, 1955.0f },
    { "mercedes-benz", "amg gt", "c190 r s black series", BodyShape::Supercar, DriveType::RWD, 0.33f, 47.0f, 1645.0f },
    { "mercedes-benz", "g63", "w463 w464 g-class amg", BodyShape::ClassicSUV, DriveType::AWD, 0.54f, 52.0f, 2560.0f },
    { "audi", "rs6", "c7 c8 avant", BodyShape::Sedan, DriveType::AWD, 0.31f, 55.0f, 2075.0f },
    { "audi", "rs7", "c7 c8 sportback", BodyShape::HatchCoupe, DriveType::AWD, 0.30f, 55.0f, 2065.0f },
    { "audi", "rs3", "8v 8y sportback", BodyShape::Sedan, DriveType::AWD, 0.32f, 58.0f, 1575.0f },
    { "audi", "r8", "v10 plus performance", BodyShape::Supercar, DriveType::AWD, 0.36f, 43.0f, 1630.0f },
    { "nissan", "gt-r", "r35 nismo gtr", BodyShape::Supercar, DriveType::AWD, 0.26f, 54.0f, 1752.0f },
    { "nissan", "skyline", "r32 r33 r34 gt-r gtr", BodyShape::HatchCoupe, DriveType::AWD, 0.34f, 55.0f, 1560.0f },
    { "nissan", "370z", "z34 nismo 350z", BodyShape::HatchCoupe, DriveType::RWD, 0.30f, 53.0f, 1496.0f },
    { "nissan", "silvia", "s15 s14 s13 spec-r", BodyShape::HatchCoupe, DriveType::RWD, 0.32f, 53.0f, 1240.0f },
    { "toyota", "supra", "a90 mk5 mkv gr", BodyShape::HatchCoupe, DriveType::RWD, 0.32f, 50.0f, 1520.0f },
    { "toyota", "supra", "a80 mk4 mkiv", BodyShape::HatchCoupe, DriveType::RWD, 0.31f, 53.0f, 1570.0f },
    { "toyota", "gr86", "gt86 zn6 zn8", BodyShape::HatchCoupe, DriveType::RWD, 0.27f, 53.0f, 1275.0f },
    { "toyota", "camry", "xv70 xv50", BodyShape::Sedan, DriveType::FWD, 0.28f, 60.0f, 1540.0f },
    { "toyota", "land cruiser", "200 300 prado", BodyShape::ClassicSUV, DriveType::AWD, 0.38f, 53.0f, 2580.0f },
    { "mitsubishi", "lancer", "evolution evo x ix viii 10 9 8", BodyShape::Sedan, DriveType::AWD, 0.32f, 57.0f, 1590.0f },
    { "subaru", "impreza", "wrx sti gd va", BodyShape::Sedan, DriveType::AWD, 0.33f, 57.0f, 1535.0f },
    { "honda", "civic", "type r fk8 fl5 ek9 ep3", BodyShape::HatchCoupe, DriveType::FWD, 0.31f, 62.0f, 1380.0f },
    { "honda", "nsx", "na1 na2", BodyShape::Supercar, DriveType::RWD, 0.32f, 42.0f, 1370.0f },
    { "mazda", "rx-7", "fd3s fd", BodyShape::HatchCoupe, DriveType::RWD, 0.29f, 50.0f, 1260.0f },
    { "mazda", "mx-5", "nd nc nb na miata", BodyShape::Sedan, DriveType::RWD, 0.33f, 50.0f, 1050.0f },
    { "ferrari", "458", "italia speciale", BodyShape::Supercar, DriveType::RWD, 0.33f, 42.0f, 1485.0f },
    { "ferrari", "488", "gtb pista f8 tributo", BodyShape::Supercar, DriveType::RWD, 0.31f, 41.0f, 1475.0f },
    { "ferrari", "812", "superfast competizione", BodyShape::Supercar, DriveType::RWD, 0.33f, 47.0f, 1630.0f },
    { "mclaren", "720s", "750s 765lt", BodyShape::Supercar, DriveType::RWD, 0.32f, 42.0f, 1419.0f },
    { "bugatti", "chiron", "pur sport super sport", BodyShape::Supercar, DriveType::AWD, 0.36f, 44.0f, 1995.0f },
    { "bugatti", "veyron", "16.4 super sport", BodyShape::Supercar, DriveType::AWD, 0.36f, 45.0f, 1888.0f },
    { "aston martin", "db12", "db11 vantage", BodyShape::HatchCoupe, DriveType::RWD, 0.32f, 48.0f, 1788.0f },
    { "skoda", "octavia", "rs vrs mk3 mk4", BodyShape::Sedan, DriveType::FWD, 0.28f, 60.0f, 1445.0f },
    { "lada", "vesta", "sport sw", BodyShape::Sedan, DriveType::FWD, 0.36f, 60.0f, 1230.0f }
};

bool lookup_car_registry(const std::string& searchQ, const std::string& lowContext, WikiResult& res) {
    std::string normQ = fold_accents_lower(searchQ);
    std::vector<std::string> qToks = split_alnum_tokens(normQ);
    if (qToks.empty()) return false;

    int qYear = 0;
    std::vector<std::string> qGens;
    for (const auto& t : qToks) {
        int yr = 0;
        if (qYear == 0 && parse_year_tok(t, yr)) qYear = yr;
        if (is_gen_code_token(t)) qGens.push_back(t);
    }

    bool modFwd = g_tel.mod_strict_fwd.load(std::memory_order_relaxed);
    bool modRwd = g_tel.mod_strict_rwd.load(std::memory_order_relaxed);

    int bestScore = -1;
    const CarRegistryEntry* best = nullptr;

    for (const auto& e : kCarRegistry) {
        std::vector<std::string> bToks = split_alnum_tokens(e.brand);
        std::vector<std::string> mToks = split_alnum_tokens(e.model);
        std::vector<std::string> gToks = split_alnum_tokens(e.gen);

        bool modelOk = true;
        for (const auto& mt : mToks) {
            if (!contains_word_ci(normQ, mt.c_str())) { modelOk = false; break; }
        }
        // Special Porsche 991/992 shorthand without typing "911"
        if (!modelOk && std::strcmp(e.model, "911") == 0 &&
            (contains_word_ci(normQ, "991") || contains_word_ci(normQ, "992") || contains_word_ci(normQ, "gt3") || contains_word_ci(normQ, "gt2")))
        {
            modelOk = true;
        }
        if (!modelOk) continue;

        bool brandPresent = true;
        for (const auto& bt : bToks) {
            if (!contains_word_ci(normQ, bt.c_str())) { brandPresent = false; break; }
        }
        // Require brand when model is short/ambiguous (m3, m5, 911, r8)
        if (!brandPresent && std::strlen(e.model) <= 3) continue;

        int genHits = 0;
        for (const auto& gt : gToks) {
            if (contains_word_ci(lowContext, gt.c_str())) ++genHits;
        }

        // If user explicitly provided a year or chassis gen code in searchQ, ensure entry matches one if listed
        if ((qYear > 0 || !qGens.empty()) && genHits == 0) {
            bool anyGenInQueryMatches = false;
            for (const auto& ug : qGens) {
                if (contains_word_ci(e.gen, ug.c_str())) { anyGenInQueryMatches = true; break; }
            }
            if (!anyGenInQueryMatches) continue;
        }

        int score = (brandPresent ? 50 : 20) + genHits * 35;
        if (modFwd && e.drive == DriveType::FWD) score += 12;
        if (modRwd && e.drive == DriveType::RWD) score += 12;

        if (score > bestScore) {
            bestScore = score;
            best = &e;
        }
    }

    if (!best) return false;

    res.found            = true;
    res.body_shape       = best->body;
    res.has_body_shape   = true;
    res.drive            = best->drive;
    res.has_drive        = true;
    res.cd               = best->cd;
    res.has_cd           = true;
    res.front_weight_pct = best->frontWt;
    res.has_front_weight = true;
    res.weight_kg        = best->weightKg;
    res.has_weight       = true;
    std::snprintf(res.article_title, sizeof(res.article_title), "%s %s", best->brand, best->model);
    std::snprintf(res.status_msg, sizeof(res.status_msg), "OK [DB]: %s %s", best->brand, best->model);
    return true;
}

DWORD WINAPI wiki_worker(LPVOID lp) {
    JobArgs* args = reinterpret_cast<JobArgs*>(lp);
    if (!args) { g_busy.store(false); return 0; }

    WikiResult res{};
    res.valid = true;
    std::strncpy(res.query, args->raw, sizeof(res.query) - 1);
    std::strncpy(res.target_slug, args->slug, sizeof(res.target_slug) - 1);

    char clean[128], shortQ[128];
    sanitize_car_query(args->raw, clean, sizeof(clean), shortQ, sizeof(shortQ));
    std::strncpy(res.clean_query, clean, sizeof(res.clean_query) - 1);

    // Enrich with generation/year hint from chassis slug ONLY when querying the active vehicle itself
    char curName[128]{};
    get_car_name(curName, sizeof(curName));
    bool sameCarQuery = (curName[0] && to_lower_ascii(curName) == to_lower_ascii(args->raw));
    std::string searchQ = clean;
    if (sameCarQuery && args->slug[0]) {
        std::vector<std::string> cleanToks = split_alnum_tokens(fold_accents_lower(clean));
        bool hasYearOrGen = false;
        for (const auto& t : cleanToks) {
            int yr = 0;
            if (parse_year_tok(t, yr) || is_gen_code_token(t)) { hasYearOrGen = true; break; }
        }
        if (!hasYearOrGen) {
            for (const auto& st : split_alnum_tokens(fold_accents_lower(args->slug))) {
                int yr = 0;
                if (parse_year_tok(st, yr) || is_gen_code_token(st)) {
                    searchQ += " " + st;
                    break;
                }
            }
        }
    }

    std::string lowFull = to_lower_ascii(std::string(args->raw) + " " + searchQ +
                                         (sameCarQuery ? (std::string(" ") + args->slug) : std::string()));
    if (!g_stop.load(std::memory_order_relaxed) && lookup_car_registry(searchQ, lowFull, res)) {
        // Matched in built-in registry (instant, offline-ready!)
    } else if (g_cfg.allow_net && !g_stop.load(std::memory_order_relaxed)) {
        std::string title;
        if (!query_wikipedia_title_for(searchQ, title) && shortQ[0] && searchQ != shortQ) {
            query_wikipedia_title_for(shortQ, title);
        } else if (!title.empty() && shortQ[0] && std::strcmp(clean, shortQ) != 0) {
            std::string lowS = fold_accents_lower(shortQ);
            std::string lowT = fold_accents_lower(title);
            for (const auto& st : split_alnum_tokens(lowS)) {
                if (is_gen_code_token(st) && !contains_word_ci(lowT, st.c_str())) {
                    std::string genTitle;
                    if (query_wikipedia_title_for(shortQ, genTitle) &&
                        contains_word_ci(fold_accents_lower(genTitle), st.c_str()))
                    {
                        title = genTitle;
                    }
                    break;
                }
            }
        }

        if (!title.empty() && !g_stop.load(std::memory_order_relaxed)) {
            std::strncpy(res.article_title, title.c_str(), sizeof(res.article_title) - 1);
            std::string wikitext;
            if (fetch_wikipedia_wikitext(title, wikitext)) {
                res.found = true;
                parse_car_infobox(wikitext, lowFull, res);
                std::snprintf(res.status_msg, sizeof(res.status_msg), "OK [Wiki]: %s", res.article_title);
            } else {
                std::snprintf(res.status_msg, sizeof(res.status_msg), "Failed to load article");
            }
        } else {
            std::snprintf(res.status_msg, sizeof(res.status_msg), "Not found (DB/Wiki)");
        }
    } else if (!g_cfg.allow_net) {
        std::snprintf(res.status_msg, sizeof(res.status_msg), "Not in DB (Network OFF)");
    }

    // Apply ONLY if not stopping, request sequence & active car slug still match!
    if (!g_stop.load(std::memory_order_relaxed)) {
        char curSlug[96];
        get_car_slug(curSlug, sizeof(curSlug));
        bool stillSameCar = (args->slug[0] == '\0' || std::strcmp(curSlug, args->slug) == 0);
        if (res.found && args->autoApply && args->seq == g_reqSeq.load(std::memory_order_relaxed) && stillSameCar) {
            if (g_cfgCsInit) EnterCriticalSection(&g_cfgCs);
            if (res.has_body_shape) {
                apply_body_shape(static_cast<int>(res.body_shape), false);
            }
            if (res.has_cd && g_cfg.aero_cd_auto) g_cfg.aero_cd = clamp_cfg_f(res.cd, 0.22f, 0.55f);
            if (res.has_drive && g_cfg.drive_override == 0) {
                g_tel.detected_drive.store(static_cast<int>(res.drive), std::memory_order_relaxed);
            }
            if (res.has_front_weight && g_cfg.weight_front_auto) {
                g_cfg.weight_front_pct = clamp_cfg_f(res.front_weight_pct, 40.0f, 62.0f);
            }
            if (g_cfgCsInit) LeaveCriticalSection(&g_cfgCs);
            res.auto_applied = true;
        }
    }

    ensure_cs();
    EnterCriticalSection(&g_wikiCs);
    g_lastRes = res;
    LeaveCriticalSection(&g_wikiCs);

    char lbuf[256];
    std::snprintf(lbuf, sizeof(lbuf),
        "[WIKI] raw='%s' clean='%s' short='%s' found=%d title='%s' body=%s cd=%.2f(%d) drv=%s(%d) wt=%.0f(%d)",
        res.query, clean, shortQ, res.found ? 1 : 0, res.article_title,
        body_shape_name_en(res.body_shape), res.cd, res.has_cd ? 1 : 0,
        drive_type_name(res.drive), res.has_drive ? 1 : 0, res.weight_kg, res.has_weight ? 1 : 0);
    log_file_line(lbuf, true);

    delete args;
    g_busy.store(false, std::memory_order_release);
    return 0;
}

} // namespace

void sanitize_car_query(const char* raw, char* outClean, size_t cleanSz, char* outShort, size_t shortSz) {
    if (!outClean || cleanSz == 0) return;
    outClean[0] = '\0';
    if (outShort && shortSz > 0) outShort[0] = '\0';
    if (!raw || !raw[0]) return;

    // Step 1: strip [...] mod tags, but turn (...) into spaces so (C8)/(2020)/(G80)/(992) stay searchable
    std::string s;
    int brDepth = 0;
    for (size_t i = 0; raw[i]; ++i) {
        char c = raw[i];
        if (c == '[') { ++brDepth; continue; }
        if (c == ']') { if (brDepth > 0) --brDepth; continue; }
        if (brDepth > 0) continue;
        if (c == '(' || c == ')' || c == '_' || c == '|' || c == '/' || c == '\\' || c == ':') c = ' ';
        s.push_back(c);
    }

    // Tokenize and filter modder/version tags
    static const char* kStripTokens[] = {
        "dn", "nimit", "rta", "b4rt", "scs", "kriechbaum", "tm", "mod", "mods",
        "edit", "edited", "pack", "rework", "fix", "by", "ets2", "ats", "car",
        "vr", "final", "beta", "alpha", "update", "updated", "v1", "v2", "v3"
    };
    static const char* kTrimTokens[] = {
        "r-line", "rline", "s-line", "sline", "m-pack", "mpack", "amg-line",
        "competition", "black", "series", "edition", "performance", "line",
        "lp580", "lp610", "lp640", "lp700", "evo", "spyder", "spider", "facelift",
        "gti", "gtd", "gte", "srt", "hellcat", "amg", "brabus", "mansory"
    };

    std::vector<std::string> cleanToks;
    std::vector<std::string> shortToks;
    size_t i = 0;
    bool hitBy = false;
    while (i < s.size()) {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        if (i >= s.size()) break;
        size_t j = i;
        while (j < s.size() && !std::isspace(static_cast<unsigned char>(s[j]))) ++j;
        std::string tok = s.substr(i, j - i);
        std::string low = to_lower_ascii(tok);
        i = j;

        if (hitBy) break; // Drop everything after "by ..."
        if (low == "by") { hitBy = true; continue; }

        // Expand common car brand/trim shorthands
        if (low == "vw") { tok = "Volkswagen"; low = "volkswagen"; }
        else if (low == "chevy") { tok = "Chevrolet"; low = "chevrolet"; }
        else if (low == "lambo") { tok = "Lamborghini"; low = "lamborghini"; }
        else if (low == "merc") { tok = "Mercedes-Benz"; low = "mercedes-benz"; }
        else if (low == "evo" && !cleanToks.empty() && to_lower_ascii(cleanToks.back()) == "lancer") {
            tok = "Evolution"; low = "evolution";
        }

        // Convert single-digit facelift generations (e.g. "7.5" / "8.5" / "mk7.5") into "Mk7" / "Mk8"
        if (low.size() == 3 && std::isdigit(static_cast<unsigned char>(low[0])) && low[1] == '.' && low[2] == '5') {
            std::string mkTok = std::string("Mk") + low[0];
            cleanToks.push_back(mkTok);
            if (shortToks.size() < 4) shortToks.push_back(mkTok);
            continue;
        }
        if (low.size() == 5 && low[0] == 'm' && low[1] == 'k' &&
            std::isdigit(static_cast<unsigned char>(low[2])) && low[3] == '.' && low[4] == '5') {
            std::string mkTok = std::string("Mk") + low[2];
            cleanToks.push_back(mkTok);
            if (shortToks.size() < 4) shortToks.push_back(mkTok);
            continue;
        }
        // Convert trailing single-digit generation (e.g. "VW Golf GTI 8" -> "Mk8") when brand+model already present
        if (low.size() == 1 && low[0] >= '2' && low[0] <= '9' && cleanToks.size() >= 2) {
            std::string mkTok = std::string("Mk") + low[0];
            cleanToks.push_back(mkTok);
            if (shortToks.size() < 4) shortToks.push_back(mkTok);
            continue;
        }

        // Skip version strings like v1.4, 1.53, 1.62.3
        if ((low.size() >= 2 && low[0] == 'v' && std::isdigit(static_cast<unsigned char>(low[1]))) ||
            (low.find('.') != std::string::npos && std::isdigit(static_cast<unsigned char>(low[0])) && low.size() >= 3)) {
            continue;
        }
        // Keep standalone 4-digit years 1960..2035 in outClean (helps distinguish C8 2020 vs C1-C7),
        // while omitting them from shortQ fallback.
        int yr = 0;
        if (parse_year_tok(low, yr)) {
            cleanToks.push_back(tok);
            continue;
        }

        bool strip = false;
        for (const char* k : kStripTokens) {
            if (low == k) { strip = true; break; }
        }
        if (strip) continue;

        cleanToks.push_back(tok);

        bool trim = false;
        for (const char* k : kTrimTokens) {
            if (low == k) { trim = true; break; }
        }
        if (!trim && shortToks.size() < 4) {
            shortToks.push_back(tok);
        }
    }

    auto joinToks = [](const std::vector<std::string>& v, char* dst, size_t dstSz) {
        std::string res;
        for (size_t k = 0; k < v.size(); ++k) {
            if (k > 0) res.push_back(' ');
            res += v[k];
        }
        std::strncpy(dst, res.c_str(), dstSz - 1);
        dst[dstSz - 1] = '\0';
    };

    joinToks(cleanToks, outClean, cleanSz);
    if (outShort && shortSz > 0) {
        joinToks(shortToks, outShort, shortSz);
    }
}

void split_car_fields(const char* rawName, char* outBrand, size_t bSz, char* outModel, size_t mSz, char* outGen, size_t gSz) {
    if (outBrand && bSz) outBrand[0] = '\0';
    if (outModel && mSz) outModel[0] = '\0';
    if (outGen   && gSz) outGen[0]   = '\0';
    if (!rawName || !rawName[0]) return;

    char clean[128], shortQ[128];
    sanitize_car_query(rawName, clean, sizeof(clean), shortQ, sizeof(shortQ));
    std::string sc = clean;
    std::vector<std::string> toks;
    size_t i = 0;
    while (i < sc.size()) {
        while (i < sc.size() && std::isspace(static_cast<unsigned char>(sc[i]))) ++i;
        if (i >= sc.size()) break;
        size_t j = i;
        while (j < sc.size() && !std::isspace(static_cast<unsigned char>(sc[j]))) ++j;
        toks.push_back(sc.substr(i, j - i));
        i = j;
    }
    if (toks.empty()) return;

    std::string yearPrefix;
    size_t idx = 0;
    int yr = 0;
    if (parse_year_tok(toks[0], yr)) {
        yearPrefix = toks[0];
        idx = 1;
    }

    std::string brand, model, gen;
    if (idx < toks.size()) {
        brand = toks[idx++];
        std::string bl = to_lower_ascii(brand);
        if ((bl == "aston" || bl == "land" || bl == "alfa" || bl == "rolls" || bl == "mercedes") && idx < toks.size()) {
            brand += " " + toks[idx++];
        }
    }
    if (idx < toks.size()) {
        model = toks[idx++];
        std::string ml = to_lower_ascii(model);
        if ((ml == "land" || ml == "range" || ml == "grand") && idx < toks.size()) {
            model += " " + toks[idx++];
        }
    }
    while (idx < toks.size()) {
        if (!gen.empty()) gen.push_back(' ');
        gen += toks[idx++];
    }
    if (!yearPrefix.empty()) {
        if (!gen.empty()) gen += " " + yearPrefix;
        else gen = yearPrefix;
    }

    if (outBrand && bSz) { std::strncpy(outBrand, brand.c_str(), bSz - 1); outBrand[bSz - 1] = '\0'; }
    if (outModel && mSz) { std::strncpy(outModel, model.c_str(), mSz - 1); outModel[mSz - 1] = '\0'; }
    if (outGen   && gSz) { std::strncpy(outGen,   gen.c_str(),   gSz - 1); outGen[gSz - 1]   = '\0'; }
}

void request_lookup(const char* rawQuery, const char* slug, bool autoApplyIfNoProfile) {
    if (g_stop.load(std::memory_order_acquire) || !rawQuery || !rawQuery[0]) return;
    if (g_busy.exchange(true, std::memory_order_acquire)) return;
    if (g_thread) {
        WaitForSingleObject(g_thread, 200);
        CloseHandle(g_thread);
        g_thread = nullptr;
    }

    auto* args = new JobArgs{};
    args->seq = g_reqSeq.fetch_add(1, std::memory_order_relaxed) + 1;
    std::strncpy(args->raw, rawQuery, sizeof(args->raw) - 1);
    if (slug) std::strncpy(args->slug, slug, sizeof(args->slug) - 1);
    args->autoApply = autoApplyIfNoProfile;

    g_thread = CreateThread(nullptr, 0, wiki_worker, args, 0, nullptr);
    if (!g_thread) {
        delete args;
        g_busy.store(false, std::memory_order_release);
    }
}

bool is_busy() {
    return g_busy.load(std::memory_order_relaxed);
}

WikiResult get_last_result() {
    if (g_stop.load(std::memory_order_acquire)) return WikiResult{};
    ensure_cs();
    EnterCriticalSection(&g_wikiCs);
    WikiResult copy = g_lastRes;
    LeaveCriticalSection(&g_wikiCs);
    return copy;
}

void open_browser_search(const char* rawQuery) {
    char clean[128], shortQ[128];
    sanitize_car_query(rawQuery, clean, sizeof(clean), shortQ, sizeof(shortQ));
    const char* q = clean[0] ? clean : (rawQuery ? rawQuery : "car specs");
    std::string url = "https://www.google.com/search?q=" + url_encode_utf8((std::string(q) + " specs drag coefficient layout weight").c_str());
    ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

bool stop() {
    g_stop.store(true, std::memory_order_relaxed);
    if (g_thread) {
        if (WaitForSingleObject(g_thread, 1500) == WAIT_TIMEOUT) {
            CloseHandle(g_thread);
            g_thread = nullptr;
            return false;
        }
        CloseHandle(g_thread);
        g_thread = nullptr;
    }
    if (g_wikiCsInit) {
        DeleteCriticalSection(&g_wikiCs);
        g_wikiCsInit = false;
    }
    return true;
}

} // namespace wiki_parser
