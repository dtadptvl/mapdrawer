#include "lab_replay.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>

namespace fs = std::filesystem;

namespace lab {

namespace {

constexpr uint32_t kDotaUmMapLine = 478;
constexpr uint32_t kDotaCmMapLine = 301;
constexpr uint32_t kNetMsgTick = 4;
constexpr uint32_t kSvcMsgServerInfo = 40;
constexpr uint32_t kDemIsCompressed = 64;
constexpr uint32_t kDemFileHeader = 1;
constexpr uint32_t kDemFileInfo = 2;
constexpr uint32_t kDemPacket = 7;
constexpr uint32_t kDemSignonPacket = 8;
constexpr uint32_t kDemFullPacket = 13;

std::string jsonEscapeR(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char b[8]{};
                    std::snprintf(b, sizeof(b), "\\u%04x", static_cast<unsigned>(c));
                    out += b;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

std::string wideToUtf8R(const std::wstring& w) {
    if (w.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

bool readVarint(const uint8_t* data, size_t n, size_t& pos, uint64_t& out) {
    out = 0;
    int shift = 0;
    for (int i = 0; i < 10; ++i) {
        if (pos >= n) return false;
        const uint8_t b = data[pos++];
        if (i == 9 && b > 1) return false;
        out |= static_cast<uint64_t>(b & 0x7F) << shift;
        if ((b & 0x80) == 0) return true;
        shift += 7;
    }
    return false;
}

bool snappyDecompress(const uint8_t* src, size_t srcLen, std::vector<uint8_t>& dst) {
    size_t pos = 0;
    uint64_t ulen64 = 0;
    if (!readVarint(src, srcLen, pos, ulen64)) return false;
    if (ulen64 > (256ULL << 20)) return false;
    const size_t ulen = static_cast<size_t>(ulen64);

    dst.clear();
    dst.reserve(ulen);

    while (pos < srcLen) {
        const uint8_t tag = src[pos++];
        const uint8_t tt = tag & 0x03;
        if (tt == 0) {
            size_t len = tag >> 2;
            if (len < 60) {
                len += 1;
            } else {
                const size_t nb = len - 59;
                if (pos + nb > srcLen) return false;
                len = 0;
                for (size_t i = 0; i < nb; ++i) {
                    len |= static_cast<size_t>(src[pos++]) << (8 * i);
                }
                len += 1;
            }
            if (len > srcLen - pos || len > ulen - dst.size()) return false;
            dst.insert(dst.end(), src + pos, src + pos + len);
            pos += len;
        } else {
            size_t len = 0;
            size_t offset = 0;
            if (tt == 1) {
                if (pos + 1 > srcLen) return false;
                len = ((tag >> 2) & 0x07) + 4;
                offset = (static_cast<size_t>(tag & 0xE0) << 3) | src[pos++];
            } else if (tt == 2) {
                if (pos + 2 > srcLen) return false;
                len = (tag >> 2) + 1;
                offset = static_cast<size_t>(src[pos]) | (static_cast<size_t>(src[pos + 1]) << 8);
                pos += 2;
            } else {
                if (pos + 4 > srcLen) return false;
                len = (tag >> 2) + 1;
                offset = static_cast<size_t>(src[pos]) |
                         (static_cast<size_t>(src[pos + 1]) << 8) |
                         (static_cast<size_t>(src[pos + 2]) << 16) |
                         (static_cast<size_t>(src[pos + 3]) << 24);
                pos += 4;
            }
            if (offset == 0 || offset > dst.size() || len > ulen - dst.size()) return false;
            for (size_t i = 0; i < len; ++i) {
                dst.push_back(dst[dst.size() - offset]);
            }
        }
    }
    return dst.size() == ulen;
}

class BitReader {
public:
    BitReader(const uint8_t* data, size_t len) : m_buf(data), m_size(len) {}

    size_t remBits() const {
        return (m_size - m_pos) * 8ULL + m_bitCount;
    }

    bool readUBitVar(uint32_t& out) {
        const uint64_t v = peekBits(34);
        const uint32_t ret = static_cast<uint32_t>(v) & 0x3F;
        constexpr uint32_t widths[] = {6, 10, 14, 34};
        const uint32_t bits = widths[ret >> 4];
        if (remBits() < bits) return false;
        skipBits(bits);
        out = bits == 6 ? ret : (ret & 15) | (static_cast<uint32_t>(v >> 6) & ((1u << (bits - 6)) - 1u)) << 4;
        return true;
    }

    bool readVarUint32(uint32_t& out) {
        out = 0;
        for (int i = 0; i < 5; ++i) {
            if (remBits() < 8) return false;
            const uint32_t b = static_cast<uint32_t>(peekBits(8));
            skipBits(8);
            if (i == 4 && b > 15) return false;
            out |= (b & 0x7F) << (7 * i);
            if ((b & 0x80) == 0) return true;
        }
        return false;
    }

    bool readBytes(size_t n, std::vector<uint8_t>& out) {
        if (remBits() < n * 8ULL) return false;
        out.resize(n);
        if (n == 0) return true;
        if ((m_bitCount & 7) == 0) {
            if (m_bitCount != 0) {
                m_pos -= m_bitCount >> 3;
                m_bitVal = 0;
                m_bitCount = 0;
            }
            if (m_pos + n > m_size) return false;
            std::memcpy(out.data(), m_buf + m_pos, n);
            m_pos += n;
            return true;
        }
        const size_t bitPos = m_pos * 8 - m_bitCount;
        const size_t bi = bitPos >> 3;
        const uint32_t sh = static_cast<uint32_t>(bitPos & 7);
        for (size_t i = 0; i < n; ++i) {
            out[i] = static_cast<uint8_t>((m_buf[bi + i] >> sh) | (m_buf[bi + i + 1] << (8 - sh)));
        }
        const size_t endIdx = bi + n;
        m_bitVal = m_buf[endIdx] >> sh;
        m_bitCount = 8 - sh;
        m_pos = endIdx + 1;
        return true;
    }

    bool skipBytes(size_t n) {
        if (remBits() < n * 8ULL) return false;
        if (n == 0) return true;
        if ((m_bitCount & 7) == 0) {
            if (m_bitCount != 0) {
                m_pos -= m_bitCount >> 3;
                m_bitVal = 0;
                m_bitCount = 0;
            }
            m_pos += n;
            return m_pos <= m_size;
        }
        const size_t bitPos = m_pos * 8 - m_bitCount + n * 8;
        const size_t bi = bitPos >> 3;
        const uint32_t sh = static_cast<uint32_t>(bitPos & 7);
        if (sh == 0) {
            m_pos = bi;
            m_bitVal = 0;
            m_bitCount = 0;
        } else {
            m_bitVal = m_buf[bi] >> sh;
            m_bitCount = 8 - sh;
            m_pos = bi + 1;
        }
        return true;
    }

private:
    void fill(uint32_t n) {
        while (n > m_bitCount && m_pos < m_size) {
            m_bitVal |= static_cast<uint64_t>(m_buf[m_pos++]) << m_bitCount;
            m_bitCount += 8;
        }
    }

    uint64_t peekBits(uint32_t n) {
        if (n > m_bitCount) fill(n);
        const uint64_t mask = (n >= 64) ? ~0ULL : ((1ULL << n) - 1ULL);
        return m_bitVal & mask;
    }

    void skipBits(uint32_t n) {
        if (n > m_bitCount) fill(n);
        const uint32_t drop = std::min(n, m_bitCount);
        m_bitVal >>= drop;
        m_bitCount -= drop;
    }

    const uint8_t* m_buf = nullptr;
    size_t m_size = 0;
    size_t m_pos = 0;
    uint64_t m_bitVal = 0;
    uint32_t m_bitCount = 0;
};

struct ProtoFieldView {
    uint32_t fieldNum = 0;
    uint32_t wireType = 0;
    uint64_t varintVal = 0;
    const uint8_t* bytesPtr = nullptr;
    size_t bytesLen = 0;
};

bool parseProtoFields(const uint8_t* data, size_t len, std::vector<ProtoFieldView>& out) {
    out.clear();
    size_t pos = 0;
    while (pos < len) {
        uint64_t tag = 0;
        if (out.size() >= 65536 || !readVarint(data, len, pos, tag) || tag < 8 || tag > UINT32_MAX) return false;
        ProtoFieldView fv;
        fv.fieldNum = static_cast<uint32_t>(tag >> 3);
        fv.wireType = static_cast<uint32_t>(tag & 7);
        if (fv.wireType == 0) {
            if (!readVarint(data, len, pos, fv.varintVal)) return false;
        } else {
            uint64_t l = 0;
            if (fv.wireType == 1) l = 8;
            else if (fv.wireType == 5) l = 4;
            else if (fv.wireType != 2 || !readVarint(data, len, pos, l)) return false;
            if (l > len - pos) return false;
            fv.bytesPtr = data + pos;
            fv.bytesLen = static_cast<size_t>(l);
            pos += fv.bytesLen;
        }
        out.push_back(fv);
    }
    return true;
}

bool decodeMapLineSubMsg(const uint8_t* data, size_t len, int32_t& outX, int32_t& outY, bool& outInit) {
    std::vector<ProtoFieldView> fields;
    if (!parseProtoFields(data, len, fields)) return false;
    for (const auto& f : fields) {
        if (f.wireType == 0) {
            if (f.fieldNum == 1) outX = static_cast<int32_t>(static_cast<uint32_t>(f.varintVal));
            else if (f.fieldNum == 2) outY = static_cast<int32_t>(static_cast<uint32_t>(f.varintVal));
            else if (f.fieldNum == 3) outInit = (f.varintVal != 0);
        }
    }
    return true;
}

std::string querySteamPathReg() {
    wchar_t buf[MAX_PATH]{};
    DWORD sz = sizeof(buf);
    LSTATUS st = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath",
                              RRF_RT_REG_SZ, nullptr, buf, &sz);
    if (st == ERROR_SUCCESS && buf[0] != L'\0') {
        return wideToUtf8R(buf);
    }
    return {};
}

} // namespace

ReplayExtractResult extractMapLinesFromDem(const std::wstring& demPath) {
    std::ifstream in(fs::path(demPath), std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        ReplayExtractResult res;
        res.replayPath = wideToUtf8R(demPath);
        res.errorMessage = "Failed to open replay file.";
        return res;
    }
    const auto sz = in.tellg();
    if (sz < 16 || sz > (512LL << 20)) {
        ReplayExtractResult res;
        res.replayPath = wideToUtf8R(demPath);
        res.errorMessage = "Replay size outside supported 16-byte to 512 MiB range.";
        return res;
    }
    std::vector<uint8_t> data(static_cast<size_t>(sz));
    in.seekg(0, std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(data.data()), sz)) {
        ReplayExtractResult res;
        res.replayPath = wideToUtf8R(demPath);
        res.errorMessage = "Failed reading replay file bytes.";
        return res;
    }
    return extractMapLinesFromDemBytes(data, wideToUtf8R(demPath));
}

ReplayExtractResult extractMapLinesFromDemBytes(const std::vector<uint8_t>& data, const std::string& labelPath) {
    ReplayExtractResult res;
    res.replayPath = labelPath;
    if (data.size() <= 16 || std::memcmp(data.data(), "PBDEMS2\0", 8) != 0) {
        res.errorMessage = "Invalid PBDEMS2 header magic.";
        return res;
    }

    size_t pos = 16;
    const size_t n = data.size();
    std::vector<uint8_t> snappyBuf;
    std::vector<ProtoFieldView> outerFields;
    std::vector<ProtoFieldView> innerFields;
    std::vector<uint8_t> msgBody;
    std::map<uint32_t, int> withinTickCounts;
    double serverTickInterval = 0.0;

    while (pos < n) {
        uint64_t cmd64 = 0, tick64 = 0, size64 = 0;
        if (!readVarint(data.data(), n, pos, cmd64) ||
            !readVarint(data.data(), n, pos, tick64) ||
            !readVarint(data.data(), n, pos, size64)) {
            res.errorMessage = "Truncated outer demo command header.";
            return res;
        }
        if (size64 > n - pos || cmd64 > UINT32_MAX) {
            res.errorMessage = "Truncated outer demo payload.";
            return res;
        }
        const uint8_t* rawPtr = data.data() + pos;
        const size_t rawLen = static_cast<size_t>(size64);
        pos += rawLen;

        const uint32_t mtype = static_cast<uint32_t>(cmd64) & ~kDemIsCompressed;
        const bool compressed = (static_cast<uint32_t>(cmd64) & kDemIsCompressed) != 0;
        const uint32_t demoTick = (static_cast<uint32_t>(tick64) == 0xFFFFFFFFU) ? 0U : static_cast<uint32_t>(tick64);

        if (mtype != kDemFileHeader && mtype != kDemFileInfo &&
            mtype != kDemPacket && mtype != kDemSignonPacket && mtype != kDemFullPacket) {
            continue;
        }

        const uint8_t* ptr = rawPtr;
        size_t plen = rawLen;
        if (compressed) {
            if (!snappyDecompress(rawPtr, rawLen, snappyBuf)) {
                res.errorMessage = "Snappy decompression failed inside demo packet.";
                return res;
            }
            ptr = snappyBuf.data();
            plen = snappyBuf.size();
        }

        if (!parseProtoFields(ptr, plen, outerFields)) {
            res.errorMessage = "Malformed demo protobuf.";
            return res;
        }
        if (mtype == kDemFileHeader) {
            for (const auto& f : outerFields) {
                if (f.fieldNum == 3 && f.wireType == 2) res.serverName.assign(reinterpret_cast<const char*>(f.bytesPtr), f.bytesLen);
                else if (f.fieldNum == 4 && f.wireType == 2) res.clientName.assign(reinterpret_cast<const char*>(f.bytesPtr), f.bytesLen);
                else if (f.fieldNum == 5 && f.wireType == 2) res.mapName.assign(reinterpret_cast<const char*>(f.bytesPtr), f.bytesLen);
                else if (f.fieldNum == 13 && f.wireType == 0) res.buildNum = static_cast<int>(f.varintVal);
            }
        } else if (mtype == kDemFileInfo) {
            for (const auto& f : outerFields) {
                if (f.fieldNum == 1 && f.wireType == 5 && f.bytesLen == 4) {
                    float fval = 0.0f;
                    std::memcpy(&fval, f.bytesPtr, 4);
                    res.playbackTimeS = fval;
                } else if (f.fieldNum == 2 && f.wireType == 0) {
                    res.playbackTicks = f.varintVal;
                } else if (f.fieldNum == 3 && f.wireType == 0) {
                    res.playbackFrames = f.varintVal;
                }
            }
        } else {
            const uint8_t* pktPtr = nullptr;
            size_t pktLen = 0;
            if (mtype == kDemPacket || mtype == kDemSignonPacket) {
                for (const auto& f : outerFields) {
                    if (f.fieldNum == 3 && f.wireType == 2) {
                        pktPtr = f.bytesPtr;
                        pktLen = f.bytesLen;
                    }
                }
            } else if (mtype == kDemFullPacket) {
                for (const auto& f : outerFields) {
                    if (f.fieldNum == 2 && f.wireType == 2) {
                        std::vector<ProtoFieldView> subFields;
                         if (!parseProtoFields(f.bytesPtr, f.bytesLen, subFields)) {
                             res.errorMessage = "Malformed full demo packet.";
                             return res;
                         }
                        for (const auto& sf : subFields) {
                            if (sf.fieldNum == 3 && sf.wireType == 2) {
                                pktPtr = sf.bytesPtr;
                                pktLen = sf.bytesLen;
                            }
                        }
                    }
                }
            }

            if (pktPtr != nullptr && pktLen > 0) {
                BitReader br(pktPtr, pktLen);
                uint32_t curNetTick = 0;
                bool hasNetTick = false;
                while (br.remBits() >= 8) {
                    uint32_t t = 0, msz = 0;
                    if (!br.readUBitVar(t) || !br.readVarUint32(msz)) {
                        res.errorMessage = "Malformed network message header.";
                        return res;
                    }
                    if (t == kNetMsgTick || t == kSvcMsgServerInfo ||
                        t == kDotaUmMapLine || t == kDotaCmMapLine) {
                        if ((t == kDotaUmMapLine || t == kDotaCmMapLine) && res.events.size() >= 250000) {
                            res.errorMessage = "Too many MapLine records for offline import.";
                            return res;
                        }
                         if (!br.readBytes(msz, msgBody) || !parseProtoFields(msgBody.data(), msgBody.size(), innerFields)) {
                             res.errorMessage = "Malformed network message.";
                             return res;
                         }
                        if (t == kNetMsgTick) {
                            for (const auto& f : innerFields) {
                                if (f.fieldNum == 1 && f.wireType == 0) {
                                    curNetTick = static_cast<uint32_t>(f.varintVal);
                                    hasNetTick = true;
                                }
                            }
                        } else if (t == kSvcMsgServerInfo) {
                            for (const auto& f : innerFields) {
                                if (f.fieldNum == 13 && f.wireType == 5 && f.bytesLen == 4) {
                                    float fval = 0.0f;
                                    std::memcpy(&fval, f.bytesPtr, 4);
                                    serverTickInterval = fval;
                                }
                            }
                        } else if (t == kDotaUmMapLine) {
                            ReplayMapLineEvent ev;
                            ev.sequenceIndex = static_cast<int>(res.events.size());
                            ev.sourceMsg = "CDOTAUserMsg_MapLine";
                            ev.demoTick = demoTick;
                            ev.netTick = curNetTick;
                            ev.hasNetTick = hasNetTick;
                            ev.withinTickOrder = withinTickCounts[demoTick]++;
                             bool hasLine = false;
                             for (const auto& f : innerFields) {
                                 if (f.fieldNum == 1 && f.wireType == 0) {
                                     ev.playerId = static_cast<int32_t>(static_cast<uint32_t>(f.varintVal));
                                 } else if (f.fieldNum == 2 && f.wireType == 2) {
                                     if (!decodeMapLineSubMsg(f.bytesPtr, f.bytesLen, ev.x, ev.y, ev.initial)) {
                                         res.errorMessage = "Malformed MapLine payload.";
                                         return res;
                                     }
                                     hasLine = true;
                                 }
                             }
                             if (hasLine) res.events.push_back(std::move(ev));
                         } else if (t == kDotaCmMapLine) {
                            ReplayMapLineEvent ev;
                            ev.sequenceIndex = static_cast<int>(res.events.size());
                            ev.sourceMsg = "CDOTAClientMsg_MapLine";
                            ev.demoTick = demoTick;
                            ev.netTick = curNetTick;
                            ev.hasNetTick = hasNetTick;
                            ev.withinTickOrder = withinTickCounts[demoTick]++;
                             bool hasLine = false;
                             for (const auto& f : innerFields) {
                                 if (f.fieldNum == 1 && f.wireType == 2) {
                                     if (!decodeMapLineSubMsg(f.bytesPtr, f.bytesLen, ev.x, ev.y, ev.initial)) {
                                         res.errorMessage = "Malformed MapLine payload.";
                                         return res;
                                     }
                                     hasLine = true;
                                 }
                             }
                             if (hasLine) res.events.push_back(std::move(ev));
                        }
                    } else {
                        if (!br.skipBytes(msz)) {
                            res.errorMessage = "Truncated network message.";
                            return res;
                        }
                    }
                }
            }
        }
    }

    double iv = serverTickInterval;
    if (!std::isfinite(res.playbackTimeS) || res.playbackTimeS < 0.0) res.playbackTimeS = 0.0;
    if ((!std::isfinite(iv) || iv <= 0.0) && res.playbackTimeS > 0.0 && res.playbackTicks > 0) {
        iv = res.playbackTimeS / static_cast<double>(res.playbackTicks);
    }
    if (!std::isfinite(iv) || iv <= 0.0) iv = 1.0 / 30.0;
    res.tickIntervalS = iv;
    res.tickRateHz = 1.0 / iv;

    std::map<int, const ReplayMapLineEvent*> prevByPlayer;
    std::map<int, int> strokeCntByPlayer;
    std::map<int, std::vector<int64_t>> nonzeroDeltas;

    for (auto& ev : res.events) {
        ev.tickIntervalS = iv;
        ev.replayTimestampS = static_cast<double>(ev.demoTick) * iv;
        auto it = prevByPlayer.find(ev.playerId);
        const bool newStroke = ev.initial || (it == prevByPlayer.end()) ||
                               (ev.demoTick < it->second->demoTick || ev.demoTick - it->second->demoTick > 30);
        if (newStroke) {
            ev.strokeId = strokeCntByPlayer[ev.playerId]++;
            ev.hasPrevInStroke = false;
        } else {
            const auto* prev = it->second;
            ev.strokeId = prev->strokeId;
            ev.hasPrevInStroke = true;
            ev.dtTicks = static_cast<int>(ev.demoTick - prev->demoTick);
            ev.dtMs = static_cast<double>(ev.dtTicks) * iv * 1000.0;
            ev.dx = static_cast<int64_t>(ev.x) - prev->x;
            ev.dy = static_cast<int64_t>(ev.y) - prev->y;
            ev.distMapUnits = std::hypot(static_cast<double>(ev.dx), static_cast<double>(ev.dy));
            if (std::abs(ev.dx) > 0) nonzeroDeltas[ev.playerId].push_back(std::abs(ev.dx));
            if (std::abs(ev.dy) > 0) nonzeroDeltas[ev.playerId].push_back(std::abs(ev.dy));
        }
        prevByPlayer[ev.playerId] = &ev;
    }

    for (auto& kv : strokeCntByPlayer) {
        const int pid = kv.first;
        ReplayPlayerSummary ps;
        ps.playerId = pid;
        ps.strokeCount = kv.second;
        const auto& nz = nonzeroDeltas[pid];
        if (!nz.empty()) {
            const int64_t minD = *std::min_element(nz.begin(), nz.end());
            const int64_t limit = (minD * 115 + 50) / 100;
            double sumC = 0.0;
            int cntC = 0;
            for (int64_t v : nz) {
                if (v <= limit) {
                    sumC += static_cast<double>(v);
                    ++cntC;
                }
            }
            if (cntC > 0) ps.minStepQuantumUnits = sumC / static_cast<double>(cntC);
        }
        res.players[pid] = ps;
    }
    for (auto& ev : res.events) {
        auto& ps = res.players.at(ev.playerId);
        ++ps.pointCount;
        if (ev.hasPrevInStroke) {
            if (ev.dtTicks == 0) ++ps.sameTickZeroDtCount;
            if (ps.minStepQuantumUnits > 0.0) {
                ev.estPixelDx = static_cast<double>(ev.dx) / ps.minStepQuantumUnits;
                ev.estPixelDy = static_cast<double>(ev.dy) / ps.minStepQuantumUnits;
            }
        }
    }

    res.parsedOk = true;
    return res;
}

ReplayDiscoveryReport discoverSessionReplays(int64_t sessionStartEpochSec, int64_t sessionEndEpochSec) {
    ReplayDiscoveryReport rep;
    std::vector<fs::path> steamLibs;
    const std::string sp = querySteamPathReg();
    if (!sp.empty()) {
        steamLibs.push_back(fs::path(sp));
        const fs::path vdf = fs::path(sp) / "steamapps" / "libraryfolders.vdf";
        std::ifstream f(vdf);
        std::string line;
        while (std::getline(f, line)) {
            auto pPos = line.find("\"path\"");
            if (pPos != std::string::npos) {
                auto q1 = line.find('"', pPos + 6);
                auto q2 = (q1 != std::string::npos) ? line.find('"', q1 + 1) : std::string::npos;
                if (q1 != std::string::npos && q2 != std::string::npos && q2 > q1 + 1) {
                    std::string raw = line.substr(q1 + 1, q2 - q1 - 1);
                    std::string norm;
                    for (size_t i = 0; i < raw.size(); ++i) {
                        if (raw[i] == '\\' && i + 1 < raw.size() && raw[i + 1] == '\\') {
                            norm.push_back('\\');
                            ++i;
                        } else {
                            norm.push_back(raw[i]);
                        }
                    }
                    steamLibs.emplace_back(norm);
                }
            }
        }
    }

    size_t matches = 0;
    for (const auto& lib : steamLibs) {
        for (const char* sub : {"steamapps/common/dota 2 beta/game/dota/replays", "steamapps/common/dota 2 beta/game/dota"}) {
            fs::path dir = lib / sub;
            std::error_code ec;
            if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) continue;
            rep.searchedDirs.push_back(dir.string());
            for (const auto& entry : fs::directory_iterator(dir, ec)) {
                if (ec || !entry.is_regular_file(ec)) continue;
                if (entry.path().extension() != ".dem") continue;
                const auto ftime = entry.last_write_time(ec);
                // Convert file_clock to system_clock epoch seconds robustly across MSVC C++17
                const auto nowFile = fs::file_time_type::clock::now();
                const auto nowSys = std::chrono::system_clock::now();
                const auto sysTp = nowSys + (ftime - nowFile);
                const int64_t epochSec = std::chrono::duration_cast<std::chrono::seconds>(sysTp.time_since_epoch()).count();
                const uint64_t fsz = entry.file_size(ec);

                const bool timeMatch = (epochSec >= sessionStartEpochSec - 10) &&
                                       (epochSec <= sessionEndEpochSec + 180);
                ReplayCandidateInfo ci;
                ci.path = entry.path().string();
                ci.sizeBytes = fsz;
                ci.mtimeEpochSec = epochSec;
                ci.matchesSessionTime = timeMatch;
                ci.statusNote = timeMatch ? "matched_session_window" : "outside_session_window_ignored";
                if (timeMatch && ++matches == 1) rep.selectedReplayPath = ci.path;
                rep.candidates.push_back(std::move(ci));
            }
        }
    }
    rep.usableReplayFound = matches == 1;
    if (!rep.usableReplayFound) rep.selectedReplayPath.clear();
    return rep;
}

std::string replayEventsToCsv(const ReplayExtractResult& res) {
    std::ostringstream ss;
    ss << "sequence_index,source_msg,demo_tick,net_tick,within_tick_order,"
          "tick_interval_s,replay_timestamp_s,player_id,stroke_id,initial,"
          "x,y,dx,dy,dist_map_units,dt_ticks,dt_ms,est_pixel_dx,est_pixel_dy\n";
    ss << std::fixed;
    for (const auto& e : res.events) {
        ss << e.sequenceIndex << ','
           << e.sourceMsg << ','
           << e.demoTick << ',';
        if (e.hasNetTick) ss << e.netTick;
        ss << ',' << e.withinTickOrder << ','
           << std::setprecision(8) << e.tickIntervalS << ','
           << std::setprecision(6) << e.replayTimestampS << ','
           << e.playerId << ','
           << e.strokeId << ','
           << (e.initial ? 1 : 0) << ','
           << e.x << ','
           << e.y << ',';
        if (e.hasPrevInStroke) {
            ss << e.dx << ',' << e.dy << ','
               << std::setprecision(2) << e.distMapUnits << ','
               << e.dtTicks << ','
               << std::setprecision(3) << e.dtMs << ','
               << std::setprecision(2) << e.estPixelDx << ','
               << std::setprecision(2) << e.estPixelDy;
        } else {
            ss << ",,,,,,";
        }
        ss << '\n';
    }
    return ss.str();
}

std::string replayResultToJson(const ReplayExtractResult& res) {
    std::ostringstream ss;
    ss << std::fixed << "{\n";
    ss << "  \"parsed_ok\": " << (res.parsedOk ? "true" : "false") << ",\n";
    ss << "  \"error\": \"" << jsonEscapeR(res.errorMessage) << "\",\n";
    ss << "  \"replay_path\": \"" << jsonEscapeR(res.replayPath) << "\",\n";
    ss << "  \"server_name\": \"" << jsonEscapeR(res.serverName) << "\",\n";
    ss << "  \"client_name\": \"" << jsonEscapeR(res.clientName) << "\",\n";
    ss << "  \"map_name\": \"" << jsonEscapeR(res.mapName) << "\",\n";
    ss << "  \"build_num\": " << res.buildNum << ",\n";
    ss << "  \"playback_time_s\": " << std::setprecision(3) << res.playbackTimeS << ",\n";
    ss << "  \"playback_ticks\": " << res.playbackTicks << ",\n";
    ss << "  \"tick_rate_hz\": " << std::setprecision(3) << res.tickRateHz << ",\n";
    ss << "  \"total_mapline_messages\": " << res.events.size() << ",\n";
    ss << "  \"players\": [\n";
    size_t pi = 0;
    for (const auto& kv : res.players) {
        const auto& ps = kv.second;
        ss << "    {\"player_id\": " << ps.playerId
           << ", \"point_count\": " << ps.pointCount
           << ", \"stroke_count\": " << ps.strokeCount
           << ", \"min_step_quantum_units\": " << std::setprecision(3) << ps.minStepQuantumUnits
           << ", \"same_tick_zero_dt_count\": " << ps.sameTickZeroDtCount << "}"
           << (++pi < res.players.size() ? "," : "") << "\n";
    }
    ss << "  ]\n";
    ss << "}\n";
    return ss.str();
}

std::string replayDiscoveryToJson(const ReplayDiscoveryReport& rep) {
    std::ostringstream ss;
    ss << "{\n";
    ss << "  \"usable_replay_found\": " << (rep.usableReplayFound ? "true" : "false") << ",\n";
    ss << "  \"selected_replay_path\": \"" << jsonEscapeR(rep.selectedReplayPath) << "\",\n";
    ss << "  \"searched_dirs\": [";
    for (size_t i = 0; i < rep.searchedDirs.size(); ++i) {
        if (i > 0) ss << ", ";
        ss << "\"" << jsonEscapeR(rep.searchedDirs[i]) << "\"";
    }
    ss << "],\n";
    ss << "  \"candidates\": [\n";
    for (size_t i = 0; i < rep.candidates.size(); ++i) {
        const auto& c = rep.candidates[i];
        ss << "    {\"path\": \"" << jsonEscapeR(c.path) << "\", \"size_bytes\": " << c.sizeBytes
           << ", \"mtime_epoch_s\": " << c.mtimeEpochSec
           << ", \"matches_session_time\": " << (c.matchesSessionTime ? "true" : "false")
           << ", \"status\": \"" << jsonEscapeR(c.statusNote) << "\"}"
           << (i + 1 < rep.candidates.size() ? "," : "") << "\n";
    }
    ss << "  ]\n";
    ss << "}\n";
    return ss.str();
}

} // namespace lab
