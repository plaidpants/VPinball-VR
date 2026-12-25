// license:GPLv3+

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

// Fixed foveated rendering: shade the sides of the view with fewer pixels, as they are blurred by the lenses and only seen from the corner
// of the eyes. This uses VK_EXT_fragment_density_map: a small texture tells the GPU how much detail each area of the image needs.
//
// Stereo rendering draws both eyes in a single pass, each one in a layer of the image, but without multiview the extension uses the same map
// for both of them. The center of the view is not at the same place for each eye, so the map keeps the detail needed by either of them.
class VRFoveation
{
public:
   struct EyeFov { float left, right, up, down; }; // Tangents, all positive

   static inline std::atomic<bool> m_supported = false; // Set when the graphics device is created
   static inline std::atomic<bool> m_enabled = false;   // Live switch
   static inline std::atomic<bool> m_strong = false;    // Live switch
   static inline std::array<EyeFov, 2> m_eyes {};       // Written before the first frame is rendered, by the render thread which is also the reader
   static inline std::atomic<bool> m_hasEyes = false;
   static inline uint32_t m_minTexelSize[2] = { 32, 32 };
   static inline uint32_t m_maxTexelSize[2] = { 32, 32 };

   static bool IsActive() { return m_supported && m_enabled && m_hasEyes; }

   static int GetTexelSize(const int axis) { return static_cast<int>(std::clamp(32u, m_minTexelSize[axis], std::max(m_minTexelSize[axis], m_maxTexelSize[axis]))); }

   struct Map
   {
      int width = 0, height = 0;
      std::vector<uint8_t> density; // 2 bytes per texel, horizontal & vertical density: 255 for full detail, 127 for one pixel out of 2,...
   };

   // Compute the map of an image. Row 0 is the top of the view.
   static Map BuildMap(const int width, const int height, const int texelWidth, const int texelHeight, const std::array<EyeFov, 2>& eyes, const bool strong)
   {
      const float fullAngle = (strong ? 17.f : 24.f) * 0.0174533f; // Full detail around the center of the lens
      const float halfAngle = (strong ? 29.f : 45.f) * 0.0174533f; // then one pixel out of 2x2, and one out of 4x4 farther
      Map map;
      map.width = (width + texelWidth - 1) / texelWidth;
      map.height = (height + texelHeight - 1) / texelHeight;
      map.density.resize(static_cast<size_t>(map.width) * map.height * 2);
      for (int y = 0; y < map.height; y++)
      {
         for (int x = 0; x < map.width; x++)
         {
            float angle = 10.f; // Smallest angle to the center of either eye, for the nearest point of the area
            for (const EyeFov& eye : eyes)
            {
               const float sx = (eye.left + eye.right) / static_cast<float>(width), sy = (eye.up + eye.down) / static_cast<float>(height);
               const float x0 = static_cast<float>(x * texelWidth) * sx - eye.left, x1 = x0 + static_cast<float>(texelWidth) * sx;
               const float y0 = static_cast<float>(y * texelHeight) * sy - eye.up, y1 = y0 + static_cast<float>(texelHeight) * sy;
               const float dx = std::max({ x0, -x1, 0.f }), dy = std::max({ y0, -y1, 0.f });
               angle = std::min(angle, std::atan(std::sqrt(dx * dx + dy * dy)));
            }
            const uint8_t density = angle < fullAngle ? 255 : angle < halfAngle ? 127 : 63;
            const size_t index = (static_cast<size_t>(y) * map.width + x) * 2;
            map.density[index] = density;
            map.density[index + 1] = density;
         }
      }
      return map;
   }

   // Share of the pixels which are still shaded, to know what to expect
   static float GetShadedPart(const Map& map)
   {
      float sum = 0.f;
      for (size_t i = 0; i < map.density.size(); i += 2)
         sum += static_cast<float>(map.density[i] + 1) * static_cast<float>(map.density[i + 1] + 1) / 65536.f;
      return map.density.empty() ? 1.f : sum / static_cast<float>(map.density.size() / 2);
   }
};
