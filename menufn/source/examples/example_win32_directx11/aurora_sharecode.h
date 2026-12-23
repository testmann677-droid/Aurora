#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Small, dependency-free helpers shared by the configuration profile codes and
// the crosshair share codes. Everything is deterministic and validates its
// input before it is used, so a corrupt code can never reach the live config.

std::string AuroraBase64UrlEncode(const std::vector<std::uint8_t>& data);
bool AuroraBase64UrlDecode(const std::string& text, std::vector<std::uint8_t>& out);
std::uint32_t AuroraChecksum32(const std::uint8_t* data, std::size_t size);

// LZSS with a 4 KB window and match lengths of 3..18. The block is prefixed by
// its uncompressed size so the decoder can stop exactly at the end.
std::vector<std::uint8_t> AuroraLzCompress(const std::vector<std::uint8_t>& input);
bool AuroraLzDecompress(const std::vector<std::uint8_t>& input, std::vector<std::uint8_t>& out);

void AuroraAppendU16(std::vector<std::uint8_t>& data, std::uint16_t value);
void AuroraAppendU32(std::vector<std::uint8_t>& data, std::uint32_t value);
bool AuroraReadU16(const std::vector<std::uint8_t>& data, std::size_t& offset, std::uint16_t& value);
bool AuroraReadU32(const std::vector<std::uint8_t>& data, std::size_t& offset, std::uint32_t& value);
