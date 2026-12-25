// license:GPLv3+

#include "core/stdafx.h"
#include "RenderCommand.h"

#include "parts/Collection.h"
#include "renderer/Renderer.h"
#include "renderer/VRDevice.h"

#include <iomanip>

RenderCommand::RenderCommand(RenderDevice* rd)
   : m_rd(rd)
{
}

RenderCommand::~RenderCommand()
{
   delete m_shaderState;
}

void RenderCommand::Clear()
{
   if (GetShaderState())
      GetShaderState()->m_samplers.clear();
   m_mb = nullptr;
}

bool RenderCommand::IsFullClear(const bool hasDepth) const
{
   if (m_command == RC_CLEAR)
      return hasDepth ? m_clearFlags == (clearType::TARGET | clearType::ZBUFFER) : (m_clearFlags & clearType::TARGET) != 0;
   //else if (m_command == RC_COPY)
   //   return hasDepth ? m_copyColor && m_copyDepth : m_copyColor;
   else
      return false;
}

void RenderCommand::Execute(const int nInstances, const bool log)
{
   if (log)
   {
      PLOGI << ToString(false);
   }

   switch (m_command)
   {
   case RC_CLEAR:
   {
      m_renderState.Apply(m_rd);
      constexpr float z = 1.0f;
      constexpr DWORD stencil = 0;

      #if defined(ENABLE_BGFX)
      const uint32_t r = (m_clearARGB & 0x000000ff);
      const uint32_t g = (m_clearARGB & 0x0000ff00) >> 8;
      const uint32_t b = (m_clearARGB & 0x00ff0000) >> 16;
      const uint32_t a = (m_clearARGB & 0xff000000) >> 24;
      const uint32_t rgba = (r << 24) | (g << 16) | (b << 8) | a;
      // BGFX applies a single clear per view when it is submitted, using the last defined clear state: combine this clear with the previous ones of the active view
      m_rd->m_activeViewClearFlags = (uint16_t)(m_rd->m_activeViewClearFlags | m_clearFlags);
      if (m_clearFlags & clearType::TARGET)
         m_rd->m_activeViewClearColor = rgba;
      bgfx::setViewClear(m_rd->m_activeViewId, m_rd->m_activeViewClearFlags, m_rd->m_activeViewClearColor);
      bgfx::touch(m_rd->m_activeViewId);

      #elif defined(ENABLE_OPENGL)
      // Default OpenGL Values
      static GLfloat clear_z = 1.f;
      static GLint clear_s = 0;
      static D3DCOLOR clear_color = 0;
      if (clear_s != stencil)
      {
         clear_s = stencil;
         glClearStencil(stencil);
      }
      if (clear_z != z)
      {
         clear_z = z;
         glClearDepthf(z);
      }
      if (clear_color != m_clearARGB)
      {
         clear_color = m_clearARGB;
         const float b = (float)(m_clearARGB & 0xff) / 255.0f;
         const float g = (float)((m_clearARGB & 0xff00) >> 8) / 255.0f;
         const float r = (float)((m_clearARGB & 0xff0000) >> 16) / 255.0f;
         const float a = (float)((m_clearARGB & 0xff000000) >> 24) / 255.0f;
         glClearColor(r, g, b, a);
      }
      glClear(m_clearFlags);

      #elif defined(ENABLE_DX9)
      CHECKD3D(m_rd->GetCoreDevice()->Clear(0, nullptr, m_clearFlags, m_clearARGB, z, stencil));

      #endif
      break;
   }

   case RC_COPY:
   {
      // Original VPX code state that on DirectX 9 StretchRect must not be called between BeginScene/EndScene.
      // This does not seem to appear in Microsoft's docs and I could not find any glitch.
      #if defined(ENABLE_DX9)
      //CHECKD3D(m_rd->GetCoreDevice()->EndScene());
      #endif

      m_copyFrom->CopyTo(m_copyTo, m_copyColor, m_copyDepth, (int)m_copySrcRect.x, (int)m_copySrcRect.y, (int)m_copySrcRect.z, (int)m_copySrcRect.w, (int)m_copyDstRect.x,
         (int)m_copyDstRect.y, (int)m_copyDstRect.z, (int)m_copyDstRect.w, m_copySrcLayer, m_copyDstLayer);

      #if defined(ENABLE_DX9)
      //CHECKD3D(m_rd->GetCoreDevice()->BeginScene());
      #endif
      break;
   }

   case RC_DRAW_QUAD_PT:
   case RC_DRAW_QUAD_PNT:
   case RC_DRAW_MESH:
   {
      m_renderState.Apply(m_rd);
      m_shaderState->SetInt(ShaderUniform::layer, RenderTarget::GetCurrentRenderLayer() < 0 ? 0 : RenderTarget::GetCurrentRenderLayer());
      m_shader->m_state->CopyTo(false, m_shaderState);
      m_shader->Begin();
      m_rd->m_curDrawCalls++;
      switch (m_command)
      {
      case RC_DRAW_QUAD_PT:
      {
         m_rd->m_curDrawnTriangles += 2;
         
         #if defined(ENABLE_BGFX)
         bgfx::TransientVertexBuffer tvb; // TODO only allocate one per frame instead of one per render command
         bgfx::allocTransientVertexBuffer(&tvb, 4, *m_rd->m_pVertexTexelDeclaration);
         memcpy(tvb.data, m_vertices, 4 * sizeof(Vertex3D_TexelOnly));
         bgfx::setVertexBuffer(0, &tvb);
         bgfx::setInstanceCount(nInstances);
         bgfx::setState(m_rd->m_bgfxState | BGFX_STATE_PT_TRISTRIP);
         bgfx::submit(m_rd->m_activeViewId, m_shader->GetCore());

         #elif defined(ENABLE_OPENGL)
         void* bufvb;
         m_rd->m_quadPTDynMeshBuffer->m_vb->Lock(bufvb);
         memcpy(bufvb, m_vertices, 4 * sizeof(Vertex3D_TexelOnly));
         m_rd->m_quadPTDynMeshBuffer->m_vb->Unlock();
         m_rd->m_quadPTDynMeshBuffer->bind();
         if (nInstances > 1)
            glDrawArraysInstanced(RenderDevice::PrimitiveTypes::TRIANGLESTRIP, m_rd->m_quadPTDynMeshBuffer->m_vb->GetVertexOffset(), 4, nInstances);
         else
            glDrawArrays(RenderDevice::PrimitiveTypes::TRIANGLESTRIP, m_rd->m_quadPTDynMeshBuffer->m_vb->GetVertexOffset(), 4);

         #elif defined(ENABLE_DX9)
         // having a VB and lock/copying stuff each time is slower on DX9 :/ (is it still true ? looks overly complicated for a very marginal benefit)
         if (m_rd->m_currentVertexDeclaration != m_rd->m_pVertexTexelDeclaration)
         {
            CHECKD3D(m_rd->GetCoreDevice()->SetVertexDeclaration(m_rd->m_pVertexTexelDeclaration));
            m_rd->m_currentVertexDeclaration = m_rd->m_pVertexTexelDeclaration;
            m_rd->m_curStateChanges++;
         }
         CHECKD3D(m_rd->GetCoreDevice()->DrawPrimitiveUP((D3DPRIMITIVETYPE)RenderDevice::TRIANGLESTRIP, 2, m_vertices, sizeof(Vertex3D_TexelOnly)));
         m_rd->m_curVertexBuffer = nullptr; // DrawPrimitiveUP sets the VB to nullptr
         #endif
         break;
      }

      case RC_DRAW_QUAD_PNT:
      {
         m_rd->m_curDrawnTriangles += 2;

         #if defined(ENABLE_BGFX)
         bgfx::TransientVertexBuffer tvb; // TODO only allocate one per frame instead of one per render command
         bgfx::allocTransientVertexBuffer(&tvb, 4, *m_rd->m_pVertexNormalTexelDeclaration);
         memcpy(tvb.data, m_vertices, 4 * sizeof(Vertex3D_NoTex2));
         bgfx::setVertexBuffer(0, &tvb);
         bgfx::setInstanceCount(nInstances);
         bgfx::setState(m_rd->m_bgfxState | BGFX_STATE_PT_TRISTRIP);
         bgfx::submit(m_rd->m_activeViewId, m_shader->GetCore());

         #elif defined(ENABLE_OPENGL)
         void* bufvb;
         m_rd->m_quadPNTDynMeshBuffer->m_vb->Lock(bufvb);
         memcpy(bufvb, m_vertices, 4 * sizeof(Vertex3D_NoTex2));
         m_rd->m_quadPNTDynMeshBuffer->m_vb->Unlock();
         m_rd->m_quadPNTDynMeshBuffer->bind();
         if (nInstances > 1)
            glDrawArraysInstanced(RenderDevice::PrimitiveTypes::TRIANGLESTRIP, m_rd->m_quadPNTDynMeshBuffer->m_vb->GetVertexOffset(), 4, nInstances);
         else
            glDrawArrays(RenderDevice::PrimitiveTypes::TRIANGLESTRIP, m_rd->m_quadPNTDynMeshBuffer->m_vb->GetVertexOffset(), 4);

         #elif defined(ENABLE_DX9)
         // having a VB and lock/copying stuff each time is slower on DX9 :/ (is it still true ? looks overly complicated for a very marginal benefit)
         if (m_rd->m_currentVertexDeclaration != m_rd->m_pVertexNormalTexelDeclaration)
         {
            CHECKD3D(m_rd->GetCoreDevice()->SetVertexDeclaration(m_rd->m_pVertexNormalTexelDeclaration));
            m_rd->m_currentVertexDeclaration = m_rd->m_pVertexNormalTexelDeclaration;
            m_rd->m_curStateChanges++;
         }
         CHECKD3D(m_rd->GetCoreDevice()->DrawPrimitiveUP((D3DPRIMITIVETYPE)RenderDevice::TRIANGLESTRIP, 2, m_vertices, sizeof(Vertex3D_NoTex2)));
         m_rd->m_curVertexBuffer = nullptr; // DrawPrimitiveUP sets the VB to nullptr
         #endif
         break;
      }

      case RC_DRAW_MESH:
      {
         unsigned int np; 
         switch (m_primitiveType)
         {
         case RenderDevice::POINTLIST: np = m_indicesCount; break;
         case RenderDevice::LINELIST: np = m_indicesCount / 2; break;
         case RenderDevice::LINESTRIP: np = std::max(0u, m_indicesCount - 1); break;
         case RenderDevice::TRIANGLELIST: np = m_indicesCount / 3; break;
         case RenderDevice::TRIANGLESTRIP: np = std::max(0u, m_indicesCount - 2); break;
         default: assert(false);
         }
         m_rd->m_curDrawnTriangles += np;

         m_mb->bind();

         if (m_mb->m_ib == nullptr)
         {
            #if defined(ENABLE_BGFX)
            if (m_mb->m_vb->m_isStatic)
               bgfx::setVertexBuffer(0, m_mb->m_vb->GetStaticBuffer(), m_mb->m_vb->GetVertexOffset() + m_startIndex, m_indicesCount);
            else
               bgfx::setVertexBuffer(0, m_mb->m_vb->GetDynamicBuffer(), m_mb->m_vb->GetVertexOffset() + m_startIndex, m_indicesCount);
            bgfx::setInstanceCount(nInstances);
            if (m_primitiveType == RenderDevice::TRIANGLELIST)
               bgfx::setState(m_rd->m_bgfxState);
            else if (m_primitiveType == RenderDevice::TRIANGLESTRIP)
               bgfx::setState(m_rd->m_bgfxState | BGFX_STATE_PT_TRISTRIP);
            else if (m_primitiveType == RenderDevice::POINTLIST)
               bgfx::setState(m_rd->m_bgfxState | BGFX_STATE_PT_POINTS);
            else
               assert(false); // Unsupported primitive type
            bgfx::submit(m_rd->m_activeViewId, m_shader->GetCore());

            #elif defined(ENABLE_OPENGL)
            //assert(0 <= m_mb->m_vb->GetVertexOffset() && m_mb->m_vb->GetVertexOffset() + m_indicesCount <= m_mb->m_vb->GetSharedBuffer()->GetCount());
            if (nInstances > 1)
               glDrawArraysInstanced(m_primitiveType, m_mb->m_vb->GetVertexOffset() + m_startIndex, m_indicesCount, nInstances);
            else
               glDrawArrays(m_primitiveType, m_mb->m_vb->GetVertexOffset() + m_startIndex, m_indicesCount);

            #elif defined(ENABLE_DX9)
            CHECKD3D(m_rd->GetCoreDevice()->DrawPrimitive((D3DPRIMITIVETYPE)m_primitiveType, m_mb->m_vb->GetVertexOffset() + m_startIndex, np));
            #endif
         }
         else
         {
            const int vertexOffset = m_mb->m_isVBOffsetApplied ? 0 : m_mb->m_vb->GetOffset();

            #if defined(ENABLE_BGFX)
            assert(vertexOffset == 0); // BGFX does not support offseted vertices. The buffers must be built accordingly
            if (m_mb->m_vb->m_isStatic)
               bgfx::setVertexBuffer(0, m_mb->m_vb->GetStaticBuffer());
            else
               bgfx::setVertexBuffer(0, m_mb->m_vb->GetDynamicBuffer());
            if (m_mb->m_ib->m_isStatic)
               bgfx::setIndexBuffer(m_mb->m_ib->GetStaticBuffer(), m_mb->m_ib->GetIndexOffset() + m_startIndex, m_indicesCount);
            else
               bgfx::setIndexBuffer(m_mb->m_ib->GetDynamicBuffer(), m_mb->m_ib->GetIndexOffset() + m_startIndex, m_indicesCount);
            bgfx::setInstanceCount(nInstances);
            switch (m_primitiveType)
            {
            case RenderDevice::TRIANGLELIST: bgfx::setState(m_rd->m_bgfxState); break;
            case RenderDevice::TRIANGLESTRIP: bgfx::setState(m_rd->m_bgfxState | BGFX_STATE_PT_TRISTRIP); break;
            case RenderDevice::LINELIST: bgfx::setState(m_rd->m_bgfxState | BGFX_STATE_LINEAA | BGFX_STATE_PT_LINES); break;
            case RenderDevice::LINESTRIP: bgfx::setState(m_rd->m_bgfxState | BGFX_STATE_LINEAA | BGFX_STATE_PT_LINESTRIP); break;
            case RenderDevice::POINTLIST: bgfx::setState(m_rd->m_bgfxState | BGFX_STATE_PT_POINTS); break;
            default: assert(false); break; // Unsupported primitive type
            }
            bgfx::submit(m_rd->m_activeViewId, m_shader->GetCore());

            #elif defined(ENABLE_OPENGL)
            const int indexOffset = m_mb->m_ib->GetOffset() + m_startIndex * m_mb->m_ib->m_sizePerIndex;
            const GLenum indexType = m_mb->m_ib->m_indexFormat == IndexBuffer::FMT_INDEX16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
            #if defined(DEBUG) && 0
            // Track invalid vertex memory reference. Very slow, only for debugging memory access exception in OpenGL
            uint8_t* tmp = new uint8_t[m_indicesCount * m_mb->m_ib->m_sizePerIndex];
            uint16_t* tmp16 = (uint16_t*)tmp;
            uint32_t* tmp32 = (uint32_t*)tmp;
            glGetNamedBufferSubData(m_mb->m_ib->GetBuffer(), indexOffset, m_indicesCount * m_mb->m_ib->m_sizePerIndex, tmp);
            //assert(m_mb->m_vb->GetVertexOffset() + m_mb->m_vb->m_count <= m_mb->m_vb->GetSharedBuffer()->GetCount());
            for (unsigned int i = 0; i < m_indicesCount; i++)
            {
               unsigned int idx = m_mb->m_ib->m_indexFormat == IndexBuffer::FMT_INDEX16 ? tmp16[i] : tmp32[i];
               assert((m_mb->m_vb->GetVertexOffset() <= vertexOffset + idx) && (vertexOffset + idx <= m_mb->m_vb->GetVertexOffset() + m_mb->m_vb->m_count));
            }
            delete[] tmp;
            #endif
            if (vertexOffset == 0)
            {
               if (nInstances > 1)
                  glDrawElementsInstanced(m_primitiveType, m_indicesCount, indexType, (void*)(intptr_t)indexOffset, nInstances);
               else
                  glDrawRangeElements(m_primitiveType, 
                     m_mb->m_vb->GetVertexOffset(), m_mb->m_vb->GetVertexOffset() + m_mb->m_vb->m_count, 
                     m_indicesCount, indexType, (void*)(intptr_t)indexOffset);
            }
            else
            {
               #if defined(__OPENGLES__)
               assert(false); // OpenGL ES does not support offseted vertices. The buffers must be built accordingly
               #else
               if (nInstances > 1)
                  glDrawElementsInstancedBaseVertex(m_primitiveType, m_indicesCount, indexType, (void*)(intptr_t)indexOffset, vertexOffset, nInstances);
               else
                  glDrawRangeElementsBaseVertex(m_primitiveType, 
                     m_mb->m_vb->GetVertexOffset(), m_mb->m_vb->GetVertexOffset() + m_mb->m_vb->m_count, 
                     m_indicesCount, indexType, (void*)(intptr_t)indexOffset, vertexOffset);
               #endif
            }

            #elif defined(ENABLE_DX9)
            CHECKD3D(m_rd->GetCoreDevice()->DrawIndexedPrimitive((D3DPRIMITIVETYPE)m_primitiveType, 
               vertexOffset, 0, m_mb->m_vb->m_count, m_mb->m_ib->GetIndexOffset() + m_startIndex, np));
            #endif
         }
         break;
      }
      default: break;
      }
      m_shader->End();

      break;
   }
   }
}


///////////////////////////////////////////////////////////////////////////////
//
//  Merging of bulb lights
//
//  Tables may have more than a hundred lights, each one being a small additive polygon drawn twice (in the scene and in the transmitted light
//  buffer). Drawing them in groups, in the same order, gives the same image with far less draw calls.

void RenderCommand::ExecuteAll(const vector<RenderCommand*>& commands, const int nInstances, const bool log)
{
   #if defined(ENABLE_BGFX)
   if (Shader::m_useFastPrograms && !log && nInstances == 2)
   {
      vector<LightBatchItem> lights;
      for (size_t i = 0; i < commands.size();)
      {
         lights.clear();
         size_t nVertices = 0, nIndices = 0, end = i;
         while (end < commands.size() && lights.size() < Shader::MaxLightBatch && (end == i || commands[end]->CanBatchLightWith(commands[i])))
         {
            std::shared_ptr<const MeshBuffer::Geometry> geometry = commands[end]->GetLightBatchGeometry();
            if (geometry == nullptr || nVertices + geometry->positions.size() > 65535)
               break;
            nVertices += geometry->positions.size();
            nIndices += geometry->indices.size();
            lights.push_back({ commands[end], std::move(geometry) });
            end++;
         }
         if (lights.size() >= 2 && ExecuteLightBatch(lights, nVertices, nIndices, nInstances))
            i = end;
         else
            commands[i++]->Execute(nInstances, log);
      }
      return;
   }
   #endif
   for (RenderCommand* cmd : commands)
      cmd->Execute(nInstances, log);
}

#if defined(ENABLE_BGFX)
std::shared_ptr<const MeshBuffer::Geometry> RenderCommand::GetLightBatchGeometry() const
{
   if (m_command != RC_DRAW_MESH || m_primitiveType != RenderDevice::TRIANGLELIST || m_startIndex != 0 || m_shaderState->GetTechnique() != ShaderTechnique::bulb_light
      || m_renderState.GetRenderState(RenderState::CLIPPLANEENABLE) == RenderState::RS_TRUE || !bgfx::isValid(m_shader->GetLightBatchProgram()))
      return nullptr;
   std::shared_ptr<const MeshBuffer::Geometry> geometry = m_mb->GetGeometry();
   return geometry != nullptr && geometry->indices.size() == m_indicesCount ? geometry : nullptr;
}

bool RenderCommand::CanBatchLightWith(const RenderCommand* other) const
{
   if (m_command != RC_DRAW_MESH || m_shader != other->m_shader || m_shaderState->GetTechnique() != other->m_shaderState->GetTechnique() || m_renderState.m_state != other->m_renderState.m_state
      || m_renderState.m_depthBias != other->m_renderState.m_depthBias)
      return false;
   for (const ShaderUniform uniform : { ShaderUniform::matRotViewProj, ShaderUniform::cameraPosWorld })
      if (memcmp(m_shaderState->GetUniformStatePtr(uniform), other->m_shaderState->GetUniformStatePtr(uniform), ShaderUniformDef::coreUniforms[static_cast<unsigned int>(uniform)].stateSize) != 0)
         return false;
   return true;
}

bool RenderCommand::ExecuteLightBatch(const vector<LightBatchItem>& lights, const size_t nVertices, const size_t nIndices, const int nInstances)
{
   RenderCommand* const first = lights[0].command;
   RenderDevice* const rd = first->m_rd;
   const uint32_t vertexCount = static_cast<uint32_t>(nVertices), indexCount = static_cast<uint32_t>(nIndices);
   if (bgfx::getAvailTransientVertexBuffer(vertexCount, *rd->m_pVertexNormalTexelDeclaration) < vertexCount || bgfx::getAvailTransientIndexBuffer(indexCount) < indexCount)
      return false;
   bgfx::TransientVertexBuffer tvb;
   bgfx::TransientIndexBuffer tib;
   bgfx::allocTransientVertexBuffer(&tvb, vertexCount, *rd->m_pVertexNormalTexelDeclaration);
   bgfx::allocTransientIndexBuffer(&tib, indexCount);

   vec4 settings[Shader::MaxLightBatch * 4];
   float* vertex = reinterpret_cast<float*>(tvb.data); // Position, normal, texture coordinates
   uint16_t* index = reinterpret_cast<uint16_t*>(tib.data);
   unsigned int offset = 0;
   for (size_t i = 0; i < lights.size(); i++)
   {
      ShaderState* const state = lights[i].command->m_shaderState;
      memcpy(&settings[i * 4 + 0], state->GetUniformStatePtr(ShaderUniform::lightCenter_maxRange), sizeof(vec4));
      memcpy(&settings[i * 4 + 1], state->GetUniformStatePtr(ShaderUniform::lightColor_intensity), sizeof(vec4));
      memcpy(&settings[i * 4 + 2], state->GetUniformStatePtr(ShaderUniform::lightColor2_falloff_power), sizeof(vec4));
      settings[i * 4 + 3] = vec4(*reinterpret_cast<const float*>(state->GetUniformStatePtr(ShaderUniform::blend_modulate_vs_add)), 0.f, 0.f, 0.f);
      for (const Vertex3Ds& position : lights[i].geometry->positions)
      {
         const float data[8] = { position.x, position.y, position.z, static_cast<float>(i), 0.f, 0.f, 0.f, 0.f };
         memcpy(vertex, data, sizeof(data));
         vertex += 8;
      }
      for (const uint16_t id : lights[i].geometry->indices)
         *index++ = static_cast<uint16_t>(offset + id);
      offset += static_cast<unsigned int>(lights[i].geometry->positions.size());
   }

   first->m_renderState.Apply(rd);
   first->m_shader->m_state->CopyTo(false, first->m_shaderState);
   first->m_shader->Begin(); // Sets the matrices (the settings of the first light are also set, but not used)
   rd->m_curDrawCalls++;
   rd->m_curDrawnTriangles += indexCount / 3;
   rd->m_batchedLights += static_cast<unsigned int>(lights.size());
   rd->m_lightBatches++;
   bgfx::setUniform(first->m_shader->GetLightBatchUniform(), settings, static_cast<uint16_t>(lights.size() * 4));
   bgfx::setVertexBuffer(0, &tvb);
   bgfx::setIndexBuffer(&tib);
   bgfx::setInstanceCount(nInstances);
   bgfx::setState(rd->m_bgfxState);
   bgfx::submit(rd->m_activeViewId, first->m_shader->GetLightBatchProgram());
   first->m_shader->End();
   return true;
}
#endif


///////////////////////////////////////////////////////////////////////////////
//
//  Default build from live render device state
//
//  Setup a render command from the live state. The aim would be to not use
//  this in the end (instead, prepare render command and lazily update them),
//  but this will help transitioning from the current implementation.

void RenderCommand::SetClear(DWORD clearFlags, DWORD clearARGB)
{
   m_command = Command::RC_CLEAR;
   m_clearFlags = clearFlags;
   m_clearARGB = clearARGB;
   m_rd->CopyRenderStates(true, m_renderState);
   if (clearFlags & clearType::TARGET)
      m_renderState.SetRenderState(RenderState::COLORWRITEENABLE, RenderState::RGBMASK_RGBA);
   if (clearFlags & clearType::ZBUFFER)
      m_renderState.SetRenderState(RenderState::ZWRITEENABLE, RenderState::RS_TRUE);
}

void RenderCommand::SetCopy(RenderTarget* from, RenderTarget* to, bool color, bool depth, const int x1, const int y1, const int w1, const int h1, const int x2, const int y2, const int w2,
   const int h2, const int srcLayer, const int dstLayer)
{
   m_command = Command::RC_COPY;
   m_copyFrom = from;
   m_copyTo = to;
   m_copyColor = color;
   m_copyDepth = depth;
   m_copySrcRect = vec4((const float)x1, (const float)y1, (const float)w1, (const float)h1);
   m_copyDstRect = vec4((const float)x2, (const float)y2, (const float)w2, (const float)h2);
   m_copySrcLayer = srcLayer;
   m_copyDstLayer = dstLayer;
}

void RenderCommand::SetDrawMesh(
   Shader* shader, std::shared_ptr<MeshBuffer> mb, const RenderDevice::PrimitiveTypes type, 
   const uint32_t startIndex, const uint32_t indexCount, const bool isTransparent, const float depth)
{
   assert(mb != nullptr);
   m_command = Command::RC_DRAW_MESH;
   m_mb = mb;
   m_primitiveType = type;
   m_startIndex = startIndex;
   m_indicesCount = indexCount;
   m_rd->CopyRenderStates(true, m_renderState);
   m_depth = depth;
   m_isTransparent = isTransparent;
   m_shader = shader;
   if (m_shaderState)
      m_shaderState->SetShader(m_shader);
   else
      m_shaderState = new ShaderState(m_shader, m_rd->UseLowPrecision());
   m_shader->m_state->CopyTo(true, m_shaderState);
}

void RenderCommand::SetDrawTexturedQuad(Shader* shader, const Vertex3D_TexelOnly* vertices, const bool isTransparent, const float depth)
{
   m_command = Command::RC_DRAW_QUAD_PT;
   memcpy(m_vertices, vertices, 4 * sizeof(Vertex3D_TexelOnly));
   m_rd->CopyRenderStates(true, m_renderState);
   m_depth = depth;
   m_isTransparent = isTransparent;
   m_shader = shader;
   if (m_shaderState)
      m_shaderState->SetShader(m_shader);
   else
      m_shaderState = new ShaderState(m_shader, m_rd->UseLowPrecision());
   m_shader->m_state->CopyTo(true, m_shaderState);
}

void RenderCommand::SetDrawTexturedQuad(Shader* shader, const Vertex3D_NoTex2* vertices, const bool isTransparent, const float depth)
{
   m_command = Command::RC_DRAW_QUAD_PNT;
   memcpy(m_vertices, vertices, 4 * sizeof(Vertex3D_NoTex2));
   m_rd->CopyRenderStates(true, m_renderState);
   m_depth = depth;
   m_isTransparent = isTransparent;
   m_shader = shader;
   if (m_shaderState)
      m_shaderState->SetShader(m_shader);
   else
      m_shaderState = new ShaderState(m_shader, m_rd->UseLowPrecision());
   m_shader->m_state->CopyTo(true, m_shaderState);
}

string RenderCommand::ToString(bool detailled) const
{
   std::stringstream ss;
   switch (m_command)
   {
   case RC_CLEAR: ss << "> Clear"; break;

   case RC_COPY: ss << "> Copy " << m_copyFrom->m_name << " => " << m_copyTo->m_name; break;

   case RC_DRAW_QUAD_PT:
   case RC_DRAW_QUAD_PNT:
   case RC_DRAW_MESH:
      if (m_command == RC_DRAW_QUAD_PT)
         ss << "> Draw Quad PT  ";
      else if (m_command == RC_DRAW_QUAD_PNT)
         ss << "> Draw Quad PNT ";
      else if (m_command == RC_DRAW_MESH)
         ss << "> Draw Mesh     ";
      ss << (m_isTransparent ? "T "s : "O "s);
      ss << std::setw(40) << Shader::GetTechniqueName(m_shaderState->GetTechnique()) << std::setw(0) << ' ' << m_renderState.GetLog();
      ss << " Depth: " << std::fixed << std::setw(8) << std::setprecision(2) << m_depth;
      if (m_command == RC_DRAW_MESH)
      {
         ss << " MB:" << std::setw(4) << std::hex << m_mb->GetSortKey() << std::dec;
         ss << " IndCount: " << std::setw(8) << m_indicesCount << ' ' << m_mb->m_name;
      }
      if (detailled)
      {
         ss << '\n' << m_shaderState->ToString();
      }
      break;
   }
   return ss.str();
}
