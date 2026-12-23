#include "aurora_sharecode.h"

#include <algorithm>
#include <cstring>

namespace
{
    const char kBase64UrlAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

    int Base64Value(char c)
    {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '-') return 62;
        if (c == '_') return 63;
        return -1;
    }

    constexpr int kWindowSize = 4096;
    constexpr int kMinMatch = 3;
    constexpr int kMaxMatch = 18;
}

std::string AuroraBase64UrlEncode(const std::vector<std::uint8_t>& data)
{
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    std::size_t index = 0;
    while (index + 2 < data.size())
    {
        const std::uint32_t block = (static_cast<std::uint32_t>(data[index]) << 16)
            | (static_cast<std::uint32_t>(data[index + 1]) << 8)
            | static_cast<std::uint32_t>(data[index + 2]);
        out.push_back(kBase64UrlAlphabet[(block >> 18) & 0x3F]);
        out.push_back(kBase64UrlAlphabet[(block >> 12) & 0x3F]);
        out.push_back(kBase64UrlAlphabet[(block >> 6) & 0x3F]);
        out.push_back(kBase64UrlAlphabet[block & 0x3F]);
        index += 3;
    }
    const std::size_t remaining = data.size() - index;
    if (remaining == 1)
    {
        const std::uint32_t block = static_cast<std::uint32_t>(data[index]) << 16;
        out.push_back(kBase64UrlAlphabet[(block >> 18) & 0x3F]);
        out.push_back(kBase64UrlAlphabet[(block >> 12) & 0x3F]);
    }
    else if (remaining == 2)
    {
        const std::uint32_t block = (static_cast<std::uint32_t>(data[index]) << 16)
            | (static_cast<std::uint32_t>(data[index + 1]) << 8);
        out.push_back(kBase64UrlAlphabet[(block >> 18) & 0x3F]);
        out.push_back(kBase64UrlAlphabet[(block >> 12) & 0x3F]);
        out.push_back(kBase64UrlAlphabet[(block >> 6) & 0x3F]);
    }
    return out;
}

bool AuroraBase64UrlDecode(const std::string& text, std::vector<std::uint8_t>& out)
{
    out.clear();
    // A Base64 group is 2 to 4 characters. A trailing group of one character
    // can never be valid, so reject it instead of silently dropping it.
    if (text.empty() || text.size() % 4 == 1)
        return false;
    std::uint32_t block = 0;
    int bits = 0;
    for (char c : text)
    {
        const int value = Base64Value(c);
        if (value < 0)
            return false;
        block = (block << 6) | static_cast<std::uint32_t>(value);
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            out.push_back(static_cast<std::uint8_t>((block >> bits) & 0xFF));
        }
    }
    return true;
}

std::uint32_t AuroraChecksum32(const std::uint8_t* data, std::size_t size)
{
    std::uint32_t hash = 2166136261u;
    for (std::size_t i = 0; i < size; ++i)
    {
        hash ^= data[i];
        hash *= 16777619u;
    }
    return hash;
}

void AuroraAppendU16(std::vector<std::uint8_t>& data, std::uint16_t value)
{
    data.push_back(static_cast<std::uint8_t>(value & 0xFF));
    data.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
}

void AuroraAppendU32(std::vector<std::uint8_t>& data, std::uint32_t value)
{
    data.push_back(static_cast<std::uint8_t>(value & 0xFF));
    data.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    data.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    data.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
}

bool AuroraReadU16(const std::vector<std::uint8_t>& data, std::size_t& offset, std::uint16_t& value)
{
    if (offset + 2 > data.size())
        return false;
    value = static_cast<std::uint16_t>(data[offset] | (data[offset + 1] << 8));
    offset += 2;
    return true;
}

bool AuroraReadU32(const std::vector<std::uint8_t>& data, std::size_t& offset, std::uint32_t& value)
{
    if (offset + 4 > data.size())
        return false;
    value = static_cast<std::uint32_t>(data[offset])
        | (static_cast<std::uint32_t>(data[offset + 1]) << 8)
        | (static_cast<std::uint32_t>(data[offset + 2]) << 16)
        | (static_cast<std::uint32_t>(data[offset + 3]) << 24);
    offset += 4;
    return true;
}

std::vector<std::uint8_t> AuroraLzCompress(const std::vector<std::uint8_t>& input)
{
    std::vector<std::uint8_t> out;
    AuroraAppendU32(out, static_cast<std::uint32_t>(input.size()));
    if (input.empty())
        return out;

    std::size_t position = 0;
    while (position < input.size())
    {
        const std::size_t flagIndex = out.size();
        out.push_back(0);
        std::uint8_t flags = 0;

        for (int item = 0; item < 8 && position < input.size(); ++item)
        {
            std::size_t bestLength = 0;
            std::size_t bestOffset = 0;
            const std::size_t windowStart = position > static_cast<std::size_t>(kWindowSize)
                ? position - kWindowSize : 0;
            const std::size_t maxLength = (std::min)(static_cast<std::size_t>(kMaxMatch), input.size() - position);

            if (maxLength >= kMinMatch)
            {
                for (std::size_t candidate = windowStart; candidate < position; ++candidate)
                {
                    std::size_t length = 0;
                    while (length < maxLength && input[candidate + length] == input[position + length])
                        ++length;
                    if (length > bestLength)
                    {
                        bestLength = length;
                        bestOffset = position - candidate;
                        if (bestLength == maxLength)
                            break;
                    }
                }
            }

            if (bestLength >= kMinMatch)
            {
                flags |= static_cast<std::uint8_t>(1u << item);
                const std::uint16_t token = static_cast<std::uint16_t>(
                    ((bestOffset & 0x0FFF) << 4) | ((bestLength - kMinMatch) & 0x0F));
                AuroraAppendU16(out, token);
                position += bestLength;
            }
            else
            {
                out.push_back(input[position]);
                ++position;
            }
        }
        out[flagIndex] = flags;
    }
    return out;
}

bool AuroraLzDecompress(const std::vector<std::uint8_t>& input, std::vector<std::uint8_t>& out)
{
    out.clear();
    std::size_t offset = 0;
    std::uint32_t expected = 0;
    if (!AuroraReadU32(input, offset, expected))
        return false;
    if (expected > 512 * 1024)
        return false;
    out.reserve(expected);

    while (offset < input.size() && out.size() < expected)
    {
        const std::uint8_t flags = input[offset++];
        for (int item = 0; item < 8 && offset < input.size() && out.size() < expected; ++item)
        {
            if ((flags & (1u << item)) != 0)
            {
                std::uint16_t token = 0;
                if (!AuroraReadU16(input, offset, token))
                    return false;
                const std::size_t distance = (token >> 4) & 0x0FFF;
                const std::size_t length = (token & 0x0F) + kMinMatch;
                if (distance == 0 || distance > out.size())
                    return false;
                for (std::size_t i = 0; i < length; ++i)
                    out.push_back(out[out.size() - distance]);
            }
            else
            {
                out.push_back(input[offset++]);
            }
        }
    }
    return out.size() == expected;
}
