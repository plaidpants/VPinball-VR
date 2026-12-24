// license:GPLv3+

#pragma once

#if defined(__ANDROID__) && defined(ENABLE_BGFX) && !defined(ENABLE_ASTC_TEXTURES)
#define ENABLE_ASTC_TEXTURES
#endif

#include <filesystem>
#include <memory>
#include <vector>

class BaseTexture;

// Image with all its mipmaps, compressed to ASTC 4x4 (1 byte per pixel)
struct AstcTexture final
{
   unsigned int m_width = 0;
   unsigned int m_height = 0;
   unsigned int m_mips = 0;
   std::vector<uint8_t> m_data;
};

#if defined(ENABLE_ASTC_TEXTURES)

// Mobile GPUs read compressed textures much faster than raw ones, as they are limited by memory bandwidth, but do not support
// the formats used on desktop. So images are compressed on the device, using ARM's encoder (part of the bimg library), the
// first time a table is played, then loaded from its cache folder.
namespace AstcCompressor
{
bool IsSupported(); // By the GPU, valid once the renderer is initialized
bool IsCandidate(const BaseTexture& image);
// From the cache if there, otherwise compressed and saved. Returns null if it failed. Thread safe
std::shared_ptr<const AstcTexture> Load(const BaseTexture& image, const uint8_t sourceMD5[16], const std::filesystem::path& cacheFolder, bool& compressed);
// Exposed for tests
std::shared_ptr<AstcTexture> Compress(const uint8_t* const pixels, const unsigned int width, const unsigned int height, const unsigned int bytesPerPixel, const bool isSRGB);
size_t GetSize(unsigned int width, unsigned int height, unsigned int mips);
}

#endif
