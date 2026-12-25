// license:GPLv3+

#pragma once

#include <cstdint>
#include <vector>

// Reduces the number of triangles of a set of meshes, without visible change: tables often use meshes with tens of thousands of triangles for
// parts which cover a few hundred pixels, which is the main limit of standalone headsets. This only relates to rendering, collisions still use the full mesh.
//
// Tables usually stack several copies of a part (for example with the lights on over the same with the lights off, fading between them). These must stay
// exactly at the same place, otherwise they would partly hide each other, so all the parts with the same triangles are processed together.
class MeshSimplifier final
{
public:
   struct Vertex // Same layout as Vertex3D_NoTex2
   {
      float x, y, z;
      float nx, ny, nz;
      float u, v;
   };

   struct Part
   {
      // Input
      const Vertex* vertices = nullptr;
      size_t vertexCount = 0;
      const unsigned int* indices = nullptr;
      size_t indexCount = 0;
      float world[4][3] {}; // Position of the part: 3 axis and translation. Must be the same for parts which are at the same place
      bool keepOrder = true; // Triangles of transparent parts are blended in order, so it should not be changed

      // Output, empty if there is no point in simplifying the part
      std::vector<Vertex> newVertices;
      std::vector<unsigned int> newIndices;
      int group = -1; // Parts with the same triangles have the same group
   };

   // Find the parts with the same triangles. Returns the number of groups
   static int FindGroups(std::vector<Part>& parts);

   // Simplify the parts of a group, with a maximum error given in world units. Can be called in parallel for different groups
   static void SimplifyGroup(const std::vector<Part*>& group, const float maxError);
};
