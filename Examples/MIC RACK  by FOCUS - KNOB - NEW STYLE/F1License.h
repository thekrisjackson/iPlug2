#pragma once

#include "IPlug_include_in_plug_hdr.h"
#include "IControls.h"

#include "../../IPlug/IPlugStructs.h"
#include "../../WDL/wdlstring.h"

#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>
#include <utility>

namespace F1 {
namespace Licensing {

class Module
{
public:
  Module(std::string product, std::string manufacturer)
  : mProduct(std::move(product))
  , mPrefix(MakePrefix(mProduct))
  {
    (void) manufacturer;
  }

  void SetSampleRate(double sr)
  {
    if (sr > 0.0)
      mSampleRate = sr;
  }

  bool IsLicensed() const { return mLicensed; }
  bool ShouldMute() const { return mMuteNow && !IsLicensed(); }
  const std::string& LastMessage() const { return mLastMessage; }
  const std::string& PendingSerial() const { return mPending; }
  const std::string& StoredSerial() const { return mSerial; }

  void SetPendingSerial(const std::string& s)
  {
    mPending = s;
  }

  void ResetDemo()
  {
    mDemoClockMs = 0.0;
    mMuteNow = false;
  }

  bool TryActivate(const std::string& serialInput, std::string& message)
  {
    std::string serial = NormalizeSerial(serialInput);
    mPending = serial;

    if (serial.size() != kTotalLen)
    {
      mLastMessage = "Invalid serial";
      message = mLastMessage;
      mLicensed = false;
      return false;
    }

    if (serial.substr(0, kPrefixLen) != mPrefix)
    {
      mLastMessage = "Wrong product";
      message = mLastMessage;
      mLicensed = false;
      return false;
    }

    const std::string nonce = serial.substr(kPrefixLen, kNonceLen);
    const std::string sig   = serial.substr(kPrefixLen + kNonceLen, kSignatureLen);

    if (!IsAlphaNum(nonce) || !IsAlphaNum(sig))
    {
      mLastMessage = "Invalid serial";
      message = mLastMessage;
      mLicensed = false;
      return false;
    }

    const std::string expected = ComputeSignature(mPrefix, nonce);
    if (expected != sig)
    {
      mLastMessage = "Invalid serial";
      message = mLastMessage;
      mLicensed = false;
      return false;
    }

    mSerial = serial;
    mLicensed = true;
    mLastMessage = "License activated";
    message = mLastMessage;
    ResetDemo();
    return true;
  }

  void ScheduleDemo(int nFrames, double sr)
  {
    if (sr > 0.0)
      mSampleRate = sr;

    if (IsLicensed())
    {
      mMuteNow = false;
      return;
    }

    const double blockMs = (mSampleRate > 0.0) ? (1000.0 * nFrames / mSampleRate) : 0.0;
    mDemoClockMs += blockMs;

    const double kPeriodMs = 15000.0;
    const double kMuteMs = 2500.0;
    const double pos = std::fmod(mDemoClockMs, kPeriodMs);
    mMuteNow = (pos < kMuteMs);
  }

  template<typename T>
  void ApplyDemoMute(T** outputs, int nFrames, int nChans)
  {
    if (!mMuteNow || IsLicensed() || !outputs)
      return;

    for (int c = 0; c < nChans; ++c)
    {
      if (!outputs[c])
        continue;
      for (int i = 0; i < nFrames; ++i)
        outputs[c][i] = static_cast<T>(0);
    }
  }

  bool Serialize(iplug::IByteChunk& chunk) const
  {
    const uint8_t lic = mLicensed ? 1u : 0u;
    chunk.Put(&lic);
    chunk.PutStr(mSerial.c_str());
    return true;
  }

  int Unserialize(const iplug::IByteChunk& chunk, int pos)
  {
    uint8_t lic = 0u;
    pos = chunk.Get(&lic, pos);
    if (pos < 0) return pos;

    WDL_String tmp;
    pos = chunk.GetStr(tmp, pos);
    if (pos < 0) return pos;

    mSerial = NormalizeSerial(tmp.Get());
    mLicensed = (lic != 0) && !mSerial.empty();
    if (!mLicensed)
      mSerial.clear();

    mPending = mSerial;
    mLastMessage = mLicensed ? "License restored" : "Demo mode";
    return pos;
  }

private:
  static constexpr int kPrefixLen = 3;
  static constexpr int kNonceLen = 10;
  static constexpr int kSignatureLen = 5;
  static constexpr int kTotalLen = kPrefixLen + kNonceLen + kSignatureLen;

  static std::string NormalizeSerial(const std::string& s)
  {
    std::string out;
    out.reserve(s.size());
    for (char c : s)
    {
      if (std::isalnum(static_cast<unsigned char>(c)))
        out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    return out;
  }

  static bool IsAlphaNum(const std::string& s)
  {
    for (char c : s)
    {
      if (!std::isalnum(static_cast<unsigned char>(c)))
        return false;
    }
    return true;
  }

  static std::string MakePrefix(const std::string& product)
  {
    std::string filtered;
    filtered.reserve(product.size());
    for (char c : product)
    {
      if (std::isalnum(static_cast<unsigned char>(c)))
        filtered.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    while (filtered.size() < static_cast<size_t>(kPrefixLen))
      filtered.push_back('X');
    filtered.resize(kPrefixLen);
    return filtered;
  }

  static std::array<uint8_t, 20> sha1Bytes(const std::string& data)
  {
    std::array<uint8_t, 20> digest{};

    auto leftRotate = [](uint32_t value, int bits) -> uint32_t {
      return (value << bits) | (value >> (32 - bits));
    };

    std::vector<uint8_t> msg(data.begin(), data.end());
    const uint64_t bitLen = static_cast<uint64_t>(msg.size()) * 8ULL;
    msg.push_back(0x80);
    while ((msg.size() % 64) != 56)
      msg.push_back(0x00);
    for (int i = 7; i >= 0; --i)
      msg.push_back(static_cast<uint8_t>((bitLen >> (i * 8)) & 0xFF));

    uint32_t h0 = 0x67452301;
    uint32_t h1 = 0xEFCDAB89;
    uint32_t h2 = 0x98BADCFE;
    uint32_t h3 = 0x10325476;
    uint32_t h4 = 0xC3D2E1F0;

    for (size_t chunk = 0; chunk < msg.size(); chunk += 64)
    {
      uint32_t w[80];
      std::memset(w, 0, sizeof(w));

      for (int i = 0; i < 16; ++i)
      {
        size_t idx = chunk + i * 4;
        w[i] = (uint32_t(msg[idx]) << 24) |
               (uint32_t(msg[idx + 1]) << 16) |
               (uint32_t(msg[idx + 2]) << 8) |
               (uint32_t(msg[idx + 3]));
      }
      for (int i = 16; i < 80; ++i)
      {
        uint32_t val = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16];
        w[i] = leftRotate(val, 1);
      }

      uint32_t a = h0;
      uint32_t b = h1;
      uint32_t c = h2;
      uint32_t d = h3;
      uint32_t e = h4;

      for (int i = 0; i < 80; ++i)
      {
        uint32_t f, k;
        if (i < 20)
        {
          f = (b & c) | ((~b) & d);
          k = 0x5A827999;
        }
        else if (i < 40)
        {
          f = b ^ c ^ d;
          k = 0x6ED9EBA1;
        }
        else if (i < 60)
        {
          f = (b & c) | (b & d) | (c & d);
          k = 0x8F1BBCDC;
        }
        else
        {
          f = b ^ c ^ d;
          k = 0xCA62C1D6;
        }

        uint32_t temp = leftRotate(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = leftRotate(b, 30);
        b = a;
        a = temp;
      }

      h0 += a;
      h1 += b;
      h2 += c;
      h3 += d;
      h4 += e;
    }

    auto writeWord = [&](uint32_t value, int offset)
    {
      digest[offset + 0] = static_cast<uint8_t>((value >> 24) & 0xFF);
      digest[offset + 1] = static_cast<uint8_t>((value >> 16) & 0xFF);
      digest[offset + 2] = static_cast<uint8_t>((value >> 8) & 0xFF);
      digest[offset + 3] = static_cast<uint8_t>(value & 0xFF);
    };

    writeWord(h0, 0);
    writeWord(h1, 4);
    writeWord(h2, 8);
    writeWord(h3, 12);
    writeWord(h4, 16);

    return digest;
  }

  static std::string Base36(uint32_t value, int digits)
  {
    static const char alphabet[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    std::string out(digits, '0');
    for (int i = digits - 1; i >= 0; --i)
    {
      out[i] = alphabet[value % 36];
      value /= 36;
    }
    return out;
  }

  static void HMACSHA1(const std::string& key, const std::string& data, std::array<uint8_t, 20>& out)
  {
    constexpr size_t blockSize = 64;
    std::array<uint8_t, blockSize> k{};

    if (key.size() > blockSize)
    {
      auto digest = sha1Bytes(key);
      std::copy(digest.begin(), digest.end(), k.begin());
    }
    else
    {
      std::copy(key.begin(), key.end(), k.begin());
    }

    std::array<uint8_t, blockSize> ipad;
    std::array<uint8_t, blockSize> opad;
    for (size_t i = 0; i < blockSize; ++i)
    {
      ipad[i] = k[i] ^ 0x36u;
      opad[i] = k[i] ^ 0x5cu;
    }

    std::string innerData;
    innerData.reserve(blockSize + data.size());
    innerData.append(reinterpret_cast<const char*>(ipad.data()), ipad.size());
    innerData.append(data);
    const auto inner = sha1Bytes(innerData);

    std::string outerData;
    outerData.reserve(blockSize + inner.size());
    outerData.append(reinterpret_cast<const char*>(opad.data()), opad.size());
    outerData.append(reinterpret_cast<const char*>(inner.data()), inner.size());
    out = sha1Bytes(outerData);
  }

  static std::string ComputeSignature(const std::string& prefix, const std::string& nonce)
  {
    std::array<uint8_t, 20> hmacBytes{};
    HMACSHA1(Secret(), prefix + ":" + nonce, hmacBytes);
    uint32_t value = (uint32_t(hmacBytes[0]) << 16) | (uint32_t(hmacBytes[1]) << 8) | uint32_t(hmacBytes[2]);
    return Base36(value, kSignatureLen);
  }

  static std::string Secret()
  {
    static const char part1[] = "F1";
    static const char part2[] = "-2025-";
    static const char part3[] = "FOCUS";
    static const char part4[] = "-LIC";
    return std::string(part1) + part2 + part3 + part4;
  }

  std::string mProduct;
  std::string mPrefix;

  bool mLicensed = false;
  bool mMuteNow = false;
  double mSampleRate = 44100.0;
  double mDemoClockMs = 0.0;

  std::string mSerial;
  std::string mPending;
  std::string mLastMessage = "Demo mode";
};

} // namespace Licensing
} // namespace F1
