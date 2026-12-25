// license:GPLv3+

#pragma once

#include "typedefs3D.h"

class VertexBuffer;
class IndexBuffer;

class MeshBuffer final
{
public:
   MeshBuffer(const string& name, std::shared_ptr<VertexBuffer> vb, std::shared_ptr<IndexBuffer> ib = nullptr, const bool applyVertexBufferOffsetToIndexBuffer = false);
   MeshBuffer(std::shared_ptr<VertexBuffer> vb, std::shared_ptr<IndexBuffer> ib = nullptr, const bool applyVertexBufferOffsetToIndexBuffer = false);
   ~MeshBuffer();
   void bind();
   unsigned int GetSortKey() const;

   std::unique_ptr<MeshBuffer> CreateEdgeMeshBuffer(const vector<unsigned int>& indices) const;
   std::unique_ptr<MeshBuffer> CreateEdgeMeshBuffer(const vector<unsigned int>& indices, const vector<Vertex3D_NoTex2>& vertices) const;

   // Copy of the mesh in main memory, allowing to merge draws of small meshes (optional)
   struct Geometry
   {
      vector<Vertex3Ds> positions;
      vector<uint16_t> indices;
   };
   void SetGeometry(std::shared_ptr<const Geometry> geometry)
   {
      const std::lock_guard lock(m_geometryMutex);
      m_geometry = std::move(geometry);
   }
   std::shared_ptr<const Geometry> GetGeometry() const
   {
      const std::lock_guard lock(m_geometryMutex);
      return m_geometry;
   }

   const string m_name;
   const std::shared_ptr<VertexBuffer> m_vb;
   const std::shared_ptr<IndexBuffer> m_ib;
   const bool m_isVBOffsetApplied; // True if vertex buffer offset is already applied to index buffer

private:
   std::shared_ptr<const Geometry> m_geometry;
   mutable std::mutex m_geometryMutex; // Defined by the logic thread, used by the render thread

public:

#if defined(ENABLE_OPENGL)
   struct SharedVAO
   {
      GLuint vb, ib, vao, ref_count;
   };
private:
   GLuint m_vao = 0;
   SharedVAO* m_sharedVAO = nullptr;
#endif
};
