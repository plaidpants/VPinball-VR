// license:GPLv3+

#include "core/stdafx.h"
#include "MeshSimplifier.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <numeric>
#include <unordered_map>

#include "meshoptimizer/meshoptimizer.h"

namespace
{

using Position = std::array<float, 3>;

Position GetPosition(const MeshSimplifier::Part& part, const unsigned int index)
{
   const MeshSimplifier::Vertex& v = part.vertices[index];
   return { v.x, v.y, v.z };
}

// Order of the triangles which only depends on their positions, not on how the mesh was exported. Each one is given by its first corner,
// the triangle starting from its lowest position
std::vector<unsigned int> GetCanonicalOrder(const MeshSimplifier::Part& part)
{
   const size_t count = part.indexCount / 3;
   std::vector<std::array<Position, 3>> keys(count);
   std::vector<unsigned int> order(count);
   for (size_t t = 0; t < count; t++)
   {
      const std::array<Position, 3> p { GetPosition(part, part.indices[t * 3]), GetPosition(part, part.indices[t * 3 + 1]), GetPosition(part, part.indices[t * 3 + 2]) };
      const unsigned int first = p[0] <= p[1] ? (p[0] <= p[2] ? 0 : 2) : (p[1] <= p[2] ? 1 : 2);
      keys[t] = { p[first], p[(first + 1) % 3], p[(first + 2) % 3] };
      order[t] = static_cast<unsigned int>(t * 3) + first;
   }
   std::ranges::stable_sort(order, [&](const unsigned int a, const unsigned int b) { return keys[a / 3] < keys[b / 3]; });
   return order;
}

unsigned int Corner(const unsigned int first, const unsigned int i) { return first / 3 * 3 + (first % 3 + i) % 3; }

bool HasSameTriangles(const MeshSimplifier::Part& a, const std::vector<unsigned int>& orderA, const MeshSimplifier::Part& b, const std::vector<unsigned int>& orderB)
{
   if (a.indexCount != b.indexCount || memcmp(a.world, b.world, sizeof(a.world)) != 0)
      return false;
   for (size_t t = 0; t < orderA.size(); t++)
      for (unsigned int i = 0; i < 3; i++)
         if (GetPosition(a, a.indices[Corner(orderA[t], i)]) != GetPosition(b, b.indices[Corner(orderB[t], i)]))
            return false;
   return true;
}

}

int MeshSimplifier::FindGroups(std::vector<Part>& parts)
{
   int nGroups = 0;
   std::unordered_multimap<uint64_t, size_t> bySize;
   std::unordered_map<size_t, std::vector<unsigned int>> orders;
   const auto getOrder = [&](const size_t i) -> const std::vector<unsigned int>&
   {
      const auto it = orders.find(i);
      return it != orders.end() ? it->second : orders.emplace(i, GetCanonicalOrder(parts[i])).first->second;
   };
   for (size_t i = 0; i < parts.size(); i++)
   {
      Part& part = parts[i];
      part.group = -1;
      const auto [begin, end] = bySize.equal_range(part.indexCount);
      for (auto it = begin; it != end && part.group < 0; ++it)
      {
         const Part& other = parts[it->second];
         if (memcmp(part.world, other.world, sizeof(part.world)) == 0 && HasSameTriangles(other, getOrder(it->second), part, getOrder(i)))
            part.group = other.group;
      }
      if (part.group < 0)
      {
         part.group = nGroups++;
         bySize.emplace(part.indexCount, i); // Only the first part of each group is compared
      }
   }
   return nGroups;
}

void MeshSimplifier::SimplifyGroup(const std::vector<Part*>& group, const float maxError)
{
   if (group.empty())
      return;
   const Part& main = *group[0];
   const size_t cornerCount = main.indexCount / 3 * 3;
   if (cornerCount == 0)
      return;

   // Match the corners of the triangles of all parts to the ones of the first part, keeping the order of the later
   std::vector<std::vector<Vertex>> corners(group.size());
   for (size_t c = 0; c < cornerCount; c++)
      corners[0].push_back(main.vertices[main.indices[c]]);
   if (group.size() > 1)
   {
      const std::vector<unsigned int> mainOrder = GetCanonicalOrder(main);
      for (size_t p = 1; p < group.size(); p++)
      {
         corners[p].resize(cornerCount);
         const std::vector<unsigned int> order = GetCanonicalOrder(*group[p]);
         for (size_t t = 0; t < mainOrder.size(); t++)
            for (unsigned int i = 0; i < 3; i++)
               corners[p][Corner(mainOrder[t], i)] = group[p]->vertices[group[p]->indices[Corner(order[t], i)]];
      }
   }

   // Merge the vertices which are the same for all parts
   std::vector<meshopt_Stream> streams;
   for (const std::vector<Vertex>& c : corners)
      streams.push_back({ c.data(), sizeof(Vertex), sizeof(Vertex) });
   std::vector<unsigned int> indices(cornerCount);
   const size_t vertexCount = meshopt_generateVertexRemapMulti(indices.data(), nullptr, cornerCount, cornerCount, streams.data(), streams.size());
   for (std::vector<Vertex>& c : corners)
      meshopt_remapVertexBuffer(c.data(), c.data(), cornerCount, sizeof(Vertex), indices.data());

   // Errors are evaluated in world units, as parts may be scaled (even with a different scale for each axis)
   std::vector<float> positions(vertexCount * 3);
   for (size_t v = 0; v < vertexCount; v++)
      for (int i = 0; i < 3; i++)
         positions[v * 3 + i] = corners[0][v].x * main.world[0][i] + corners[0][v].y * main.world[1][i] + corners[0][v].z * main.world[2][i] + main.world[3][i];
   const float extent = meshopt_simplifyScale(positions.data(), vertexCount, 3 * sizeof(float));
   if (!(extent > 0.f) || !std::isfinite(extent))
      return;

   // Keep the shading: a change of the normal by 0.1 (6 degrees) has the same weight as moving the surface by a quarter of the allowed error,
   // and textures may slide by twice the allowed error
   constexpr size_t maxUVs = 3;
   const size_t nUVs = std::min(corners.size(), maxUVs);
   const size_t nAttributes = 3 + 2 * nUVs;
   std::vector<float> attributes(vertexCount * nAttributes);
   std::vector<float> weights(nAttributes);
   for (int i = 0; i < 3; i++)
      weights[i] = 2.5f * maxError / extent;
   for (size_t v = 0; v < vertexCount; v++)
   {
      float* const a = attributes.data() + v * nAttributes;
      const Vertex& vertex = corners[0][v];
      const float length = std::sqrt(vertex.nx * vertex.nx + vertex.ny * vertex.ny + vertex.nz * vertex.nz);
      const float scale = length > 0.f && std::isfinite(length) ? 1.f / length : 0.f;
      a[0] = vertex.nx * scale;
      a[1] = vertex.ny * scale;
      a[2] = vertex.nz * scale;
      for (size_t uv = 0; uv < nUVs; uv++)
      {
         a[3 + uv * 2] = std::isfinite(corners[uv][v].u) ? corners[uv][v].u : 0.f;
         a[4 + uv * 2] = std::isfinite(corners[uv][v].v) ? corners[uv][v].v : 0.f;
      }
   }
   for (size_t uv = 0; uv < nUVs; uv++)
   {
      double area = 0., uvArea = 0.;
      for (size_t c = 0; c < cornerCount; c += 3)
      {
         const float* const p0 = &positions[indices[c] * 3];
         const float* const p1 = &positions[indices[c + 1] * 3];
         const float* const p2 = &positions[indices[c + 2] * 3];
         const float e1[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] }, e2[3] = { p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2] };
         const float n[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
         area += std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
         const float* const t0 = &attributes[indices[c] * nAttributes + 3 + uv * 2];
         const float* const t1 = &attributes[indices[c + 1] * nAttributes + 3 + uv * 2];
         const float* const t2 = &attributes[indices[c + 2] * nAttributes + 3 + uv * 2];
         uvArea += std::abs((t1[0] - t0[0]) * (t2[1] - t0[1]) - (t1[1] - t0[1]) * (t2[0] - t0[0]));
      }
      const float worldPerUV = uvArea > 1e-9 ? static_cast<float>(std::sqrt(area / uvArea)) : 0.f;
      weights[3 + uv * 2] = weights[4 + uv * 2] = std::isfinite(worldPerUV) ? 0.5f * worldPerUV / extent : 0.f;
   }

   std::vector<unsigned int> simplified(cornerCount);
   const size_t count = meshopt_simplifyWithAttributes(simplified.data(), indices.data(), cornerCount, positions.data(), vertexCount, 3 * sizeof(float), attributes.data(),
      nAttributes * sizeof(float), weights.data(), nAttributes, nullptr, 0, maxError, meshopt_SimplifyErrorAbsolute, nullptr);
   if (count == 0 || count > cornerCount * 9 / 10)
      return;
   simplified.resize(count);

   for (size_t p = 0; p < group.size(); p++)
   {
      Part& part = *group[p];
      part.newIndices = simplified;
      if (!part.keepOrder)
         meshopt_optimizeVertexCache(part.newIndices.data(), simplified.data(), count, vertexCount);
      part.newVertices.resize(vertexCount);
      part.newVertices.resize(meshopt_optimizeVertexFetch(part.newVertices.data(), part.newIndices.data(), count, corners[p].data(), vertexCount, sizeof(Vertex)));
   }
}
