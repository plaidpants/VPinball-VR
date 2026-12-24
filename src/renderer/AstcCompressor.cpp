// license:GPLv3+

#include "core/stdafx.h"

#include "AstcCompressor.h"

#if defined(ENABLE_ASTC_TEXTURES)

#include "Texture.h"
#include "utils/color.h"

#include <astcenc.h>
#include <fstream>

namespace
{
struct CacheHeader
{
   char m_magic[4] = { 'V', 'P', 'A', 'S' };
   uint32_t m_version = 1;
   uint32_t m_width = 0;
   uint32_t m_height = 0;
   uint32_t m_mips = 0;
   uint32_t m_size = 0;
};

unsigned int GetMipCount(const unsigned int width, const unsigned int height)
{
   unsigned int mips = 1;
   while ((max(width, height) >> mips) != 0)
      mips++;
   return mips;
}

// Averages 2x2 pixels in linear space
void Downsample(const vector<uint8_t>& src, const unsigned int sw, const unsigned int sh, vector<uint8_t>& dst, const unsigned int dw, const unsigned int dh, const bool isSRGB)
{
   static const std::array<float, 256> toLinear = []()
   {
      std::array<float, 256> table;
      for (int i = 0; i < 256; i++)
         table[i] = InvsRGB(static_cast<float>(i) / 255.f);
      return table;
   }();
   static const std::array<uint8_t, 4096> toSRGB = []()
   {
      std::array<uint8_t, 4096> table;
      for (int i = 0; i < 4096; i++)
         table[i] = static_cast<uint8_t>(sRGB(static_cast<float>(i) / 4095.f) * 255.f + 0.5f);
      return table;
   }();
   dst.resize(static_cast<size_t>(dw) * dh * 4);
   uint8_t* d = dst.data();
   for (unsigned int y = 0; y < dh; y++)
   {
      const uint8_t* const row0 = src.data() + static_cast<size_t>(min(2 * y, sh - 1)) * sw * 4;
      const uint8_t* const row1 = src.data() + static_cast<size_t>(min(2 * y + 1, sh - 1)) * sw * 4;
      for (unsigned int x = 0; x < dw; x++, d += 4)
      {
         const size_t x0 = static_cast<size_t>(min(2 * x, sw - 1)) * 4, x1 = static_cast<size_t>(min(2 * x + 1, sw - 1)) * 4;
         for (int c = 0; c < 4; c++)
         {
            if (isSRGB && c < 3)
               d[c] = toSRGB[static_cast<int>((toLinear[row0[x0 + c]] + toLinear[row0[x1 + c]] + toLinear[row1[x0 + c]] + toLinear[row1[x1 + c]]) * (4095.f / 4.f) + 0.5f)];
            else
               d[c] = static_cast<uint8_t>((row0[x0 + c] + row0[x1 + c] + row1[x0 + c] + row1[x1 + c] + 2) / 4);
         }
      }
   }
}

std::shared_ptr<const AstcTexture> ReadCache(const std::filesystem::path& path, const unsigned int width, const unsigned int height)
{
   std::ifstream file(path, std::ios::binary);
   CacheHeader header;
   const CacheHeader expected;
   if (!file || !file.read(reinterpret_cast<char*>(&header), sizeof(header)) || memcmp(header.m_magic, expected.m_magic, sizeof(header.m_magic)) != 0
      || header.m_version != expected.m_version || header.m_width != width || header.m_height != height || header.m_mips != GetMipCount(width, height)
      || header.m_size != AstcCompressor::GetSize(width, height, header.m_mips))
      return nullptr;
   auto texture = std::make_shared<AstcTexture>();
   texture->m_width = width;
   texture->m_height = height;
   texture->m_mips = header.m_mips;
   texture->m_data.resize(header.m_size);
   if (!file.read(reinterpret_cast<char*>(texture->m_data.data()), header.m_size))
      return nullptr;
   return texture;
}

void WriteCache(const std::filesystem::path& path, const AstcTexture& texture)
{
   CacheHeader header;
   header.m_width = texture.m_width;
   header.m_height = texture.m_height;
   header.m_mips = texture.m_mips;
   header.m_size = static_cast<uint32_t>(texture.m_data.size());
   // Written aside then renamed, so that a partial file (application closed, storage full,...) is never used
   std::filesystem::path tmp = path;
   tmp += ".tmp";
   bool ok;
   {
      std::ofstream file(tmp, std::ios::binary | std::ios::trunc);
      file.write(reinterpret_cast<const char*>(&header), sizeof(header));
      file.write(reinterpret_cast<const char*>(texture.m_data.data()), static_cast<std::streamsize>(texture.m_data.size()));
      file.close();
      ok = !file.fail();
   }
   std::error_code ec;
   if (ok)
      std::filesystem::rename(tmp, path, ec);
   if (!ok || ec)
      std::filesystem::remove(tmp, ec);
}
}

namespace AstcCompressor
{

bool IsSupported()
{
   constexpr uint32_t needed = BGFX_CAPS_FORMAT_TEXTURE_2D | BGFX_CAPS_FORMAT_TEXTURE_2D_SRGB;
   return (bgfx::getCaps()->formats[bgfx::TextureFormat::ASTC4x4] & needed) == needed;
}

bool IsCandidate(const BaseTexture& image)
{
   const BaseTexture::Format format = image.m_format;
   return image.width() >= 128 && image.height() >= 128 && image.datac() != nullptr
      && (format == BaseTexture::RGB || format == BaseTexture::RGBA || format == BaseTexture::SRGB || format == BaseTexture::SRGBA);
}

size_t GetSize(unsigned int width, unsigned int height, unsigned int mips)
{
   size_t size = 0;
   for (unsigned int mip = 0; mip < mips; mip++)
      size += static_cast<size_t>((max(1u, width >> mip) + 3) / 4) * ((max(1u, height >> mip) + 3) / 4) * 16;
   return size;
}

std::shared_ptr<AstcTexture> Compress(const uint8_t* const pixels, const unsigned int width, const unsigned int height, const unsigned int bytesPerPixel, const bool isSRGB)
{
   astcenc_config config {};
   if (astcenc_config_init(isSRGB ? ASTCENC_PRF_LDR_SRGB : ASTCENC_PRF_LDR, 4, 4, 1, ASTCENC_PRE_FAST, 0, &config) != ASTCENC_SUCCESS)
      return nullptr;
   astcenc_context* context = nullptr;
   if (astcenc_context_alloc(&config, 1, &context) != ASTCENC_SUCCESS) // Images are already compressed in parallel
      return nullptr;

   auto texture = std::make_shared<AstcTexture>();
   texture->m_width = width;
   texture->m_height = height;
   texture->m_mips = GetMipCount(width, height);
   texture->m_data.resize(GetSize(width, height, texture->m_mips));

   const size_t nPixels = static_cast<size_t>(width) * height;
   vector<uint8_t> level(nPixels * 4), next;
   if (bytesPerPixel == 4)
      memcpy(level.data(), pixels, level.size());
   else
      for (size_t i = 0; i < nPixels; i++)
      {
         level[i * 4 + 0] = pixels[i * 3 + 0];
         level[i * 4 + 1] = pixels[i * 3 + 1];
         level[i * 4 + 2] = pixels[i * 3 + 2];
         level[i * 4 + 3] = 255;
      }

   static constexpr astcenc_swizzle swizzle { ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A };
   unsigned int w = width, h = height;
   size_t offset = 0;
   bool ok = true;
   for (unsigned int mip = 0; ok && mip < texture->m_mips; mip++)
   {
      if (mip > 0)
      {
         const unsigned int dw = max(1u, w >> 1), dh = max(1u, h >> 1);
         Downsample(level, w, h, next, dw, dh, isSRGB);
         std::swap(level, next);
         w = dw;
         h = dh;
      }
      void* slice = level.data();
      astcenc_image image { w, h, 1, ASTCENC_TYPE_U8, &slice };
      const size_t size = GetSize(w, h, 1);
      ok = astcenc_compress_image(context, &image, &swizzle, texture->m_data.data() + offset, size, 0) == ASTCENC_SUCCESS && astcenc_compress_reset(context) == ASTCENC_SUCCESS;
      offset += size;
   }
   astcenc_context_free(context);
   return ok ? texture : nullptr;
}

std::shared_ptr<const AstcTexture> Load(const BaseTexture& image, const uint8_t sourceMD5[16], const std::filesystem::path& cacheFolder, bool& compressed)
{
   compressed = false;
   std::filesystem::path path;
   if (!cacheFolder.empty())
   {
      string name;
      for (int i = 0; i < 16; i++)
         name += std::format("{:02x}", sourceMD5[i]);
      path = cacheFolder / std::format("{}_{}x{}.astc", name, image.width(), image.height());
      if (std::shared_ptr<const AstcTexture> cached = ReadCache(path, image.width(), image.height()); cached)
         return cached;
   }
   compressed = true;
   const std::shared_ptr<const AstcTexture> texture
      = Compress(static_cast<const uint8_t*>(image.datac()), image.width(), image.height(), image.HasAlpha() ? 4 : 3, !BaseTexture::IsLinearFormat(image.m_format));
   if (texture && !path.empty())
      WriteCache(path, *texture);
   return texture;
}

}

#endif
