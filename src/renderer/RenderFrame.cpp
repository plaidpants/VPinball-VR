// license:GPLv3+

#include "core/stdafx.h"
#include "RenderFrame.h"
#include "RenderPass.h"
#include "RenderCommand.h"
#include "RenderDevice.h"
#include <map>
#include <unordered_map>
#include <unordered_set>

// Uncomment this for logging pass sorting/splitting
//#define LOG_PASS_SORTING

RenderFrame::RenderFrame(RenderDevice* renderDevice)
   : m_rd(renderDevice)
   , m_rdState(std::make_unique<RenderDeviceState>(renderDevice))
{
}

RenderFrame::~RenderFrame()
{
   for (auto item : m_commandPool)
      delete item;
   for (auto item : m_passPool)
      delete item;
   for (auto item : m_passes)
      delete item;
}

RenderPass* RenderFrame::AddPass(const string& name, RenderTarget* const rt)
{
   RenderPass* pass;
   if (m_passPool.empty())
   {
      pass = new RenderPass(name, rt);
   }
   else
   {
      pass = m_passPool.back();
      m_passPool.pop_back();
      pass->Reset(name, rt);
   }
   m_passes.push_back(pass);
   return pass;
}

RenderCommand* RenderFrame::NewCommand()
{
   if (m_commandPool.empty())
   {
      return new RenderCommand(m_rd);
   }
   else
   {
      RenderCommand* item = m_commandPool.back();
      m_commandPool.pop_back();
      return item;
   }
}

void RenderFrame::SortPasses(RenderPass* finalPass, vector<RenderPass*>& sortedPasses)
{
   assert(std::ranges::find(sortedPasses, finalPass) == sortedPasses.end());
   sortedPasses.reserve(m_passes.size());
   vector<RenderPass*> waitingPasses; // Used passes gathered recursively from final pass, waiting to be sorted
   waitingPasses.reserve(2 * m_passes.size());
   sortedPasses.push_back(finalPass); // start with the final pass
   waitingPasses.insert(waitingPasses.begin(), finalPass->m_dependencies.begin(), finalPass->m_dependencies.end());
   while (!waitingPasses.empty())
   {
      // Select first pass not yet inserted
      RenderPass* const pass = waitingPasses.back();
      waitingPasses.pop_back();
      if (pass->m_sortKey != 0)
         continue;
      // Mark as inserted and enqueue dependencies for later insertion
      pass->m_sortKey = 1;
      waitingPasses.insert(waitingPasses.end(), pass->m_dependencies.begin(), pass->m_dependencies.end());
      // Find first consumers already placed in the sorted list
      std::vector<RenderPass*>::iterator itPass = sortedPasses.begin();
      while (FindIndexOf((*itPass)->m_dependencies, pass) == -1)
         ++itPass;
      const std::vector<RenderPass*>::iterator itPassFirstConsumer = itPass;
      // Select insertion position, moving back from first consumer while dependencies & render target constraints are still satisfied, trying to reach a pass using the same RT to optimize merging
      while (true)
      {
         if (itPass == sortedPasses.begin()) // No optimisation found: defaults to place before first consumer
         {
            itPass = itPassFirstConsumer;
            break;
         }
         --itPass;
         if (FindIndexOf(pass->m_dependencies, (*itPass)) != -1 // Invalid since we would end up before one of our dependencies: defaults to place before first consumer
            || FindIndexOf((*itPass)->m_referencedRT, pass->m_rt) != -1) // Invalid since we would overwrite the needed content of a previous pass: defaults to place before first consumer
         {
            itPass = itPassFirstConsumer;
            break;
         }
         if ((*itPass)->m_rt == pass->m_rt) // Here, would place us just after a pass on the same render target, place it after it
         {
            break;
         }
      }
      // Insert pass before the selected place, inherit constraint from follower if any
      pass->m_referencedRT.insert(pass->m_referencedRT.begin(), (*itPass)->m_referencedRT.begin(), (*itPass)->m_referencedRT.end());
      itPass = sortedPasses.insert(itPass, pass);
      // Add render target constraints from our insertion position toward all consumers (to avoid inserting a pass that would overwrite the content of the render target while it is expected by a consumer)
      std::vector<RenderPass*>::iterator itInsertionPoint = itPass, itPassLastConsumer = itPass;
      while (itInsertionPoint != sortedPasses.end())
      {
         if (FindIndexOf((*itInsertionPoint)->m_dependencies, pass) != -1)
            itPassLastConsumer = itInsertionPoint;
         ++itInsertionPoint;
      }
      while (itPass != itPassLastConsumer)
      {
         ++itPass;
         (*itPass)->m_referencedRT.push_back(pass->m_rt);
      }
   }
   // Merge consecutive passes using the same RT [Warning, dependencies are not updated (not needed) making the log after sort incorrect]
   for (std::vector<RenderPass*>::iterator itPass = sortedPasses.begin(); itPass != sortedPasses.end();)
   {
      const std::vector<RenderPass*>::iterator nextPass = itPass + 1;
      if (nextPass != sortedPasses.end() && (*nextPass)->m_mergeable && (*itPass)->m_rt == (*nextPass)->m_rt)
      {
         (*nextPass)->m_depthReadback |= (*itPass)->m_depthReadback;
         (*nextPass)->m_commands.insert((*nextPass)->m_commands.begin(), (*itPass)->m_commands.begin(), (*itPass)->m_commands.end());
         (*itPass)->m_commands.clear();
         itPass = sortedPasses.erase(itPass);
      }
      else
         ++itPass;
   }
}

// Evaluate how well draw calls are batched: how many could be merged if parts were sharing more of their settings
void RenderFrame::LogBatchStats(const vector<RenderPass*>& sortedPasses) const
{
   struct Draw
   {
      ShaderState::BatchKeys keys;
      uint64_t state; // Render state, primitive kind and vertex format
      vector<std::pair<ShaderUniform, uint64_t>> uniforms;
   };
   const auto combine = [](std::initializer_list<uint64_t> values)
   {
      uint64_t h = 14695981039346656037ull;
      for (const uint64_t v : values)
         h = ((h ^ v) * 1099511628211ull) ^ (h >> 29);
      return h;
   };

   const RenderPass* mainPass = nullptr;
   unsigned int totalDraws = 0;
   for (const RenderPass* const pass : sortedPasses)
   {
      const unsigned int nDraws = static_cast<unsigned int>(std::ranges::count_if(pass->m_commands, [](const RenderCommand* cmd) { return cmd->IsDrawCommand(); }));
      totalDraws += nDraws;
      if (nDraws < 10)
         continue;
      if (mainPass == nullptr || pass->m_commands.size() > mainPass->m_commands.size())
         mainPass = pass;

      unsigned int nOpaque = 0, nIndices = 0;
      unsigned int runSame = 0, runTransform = 0, runTexture = 0, runMaterial = 0; // Batches when keeping the current order
      std::unordered_set<uint64_t> techniques, textures, materials, transforms, states;
      std::unordered_set<uint64_t> freeSame, freeTransform, freeTexture, freeMaterial; // Batches of opaque parts if freely ordered
      Draw prev {};
      bool hasPrev = false;
      for (const RenderCommand* const cmd : pass->m_commands)
      {
         if (!cmd->IsDrawCommand())
         {
            hasPrev = false;
            continue;
         }
         const uint64_t technique = static_cast<uint64_t>(cmd->GetShaderState()->GetTechnique());
         Draw draw { cmd->GetShaderState()->GetBatchKeys(), combine({ cmd->GetRenderState().m_state, technique, cmd->IsDrawMeshCommand() ? 1ull : 0ull }), {} };
         nIndices += cmd->GetIndicesCount();
         const bool sameState = hasPrev && prev.state == draw.state;
         const bool sameTransform = prev.keys.transform == draw.keys.transform;
         const bool sameTextures = prev.keys.textures == draw.keys.textures;
         const bool sameMaterial = prev.keys.material == draw.keys.material;
         runSame += sameState && sameMaterial && sameTextures && sameTransform ? 0 : 1;
         runTransform += sameState && sameMaterial && sameTextures ? 0 : 1;
         runTexture += sameState && sameMaterial ? 0 : 1;
         runMaterial += sameState && sameTextures ? 0 : 1;
         if (!cmd->IsTransparent())
         {
            nOpaque++;
            freeSame.insert(combine({ draw.state, draw.keys.material, draw.keys.textures, draw.keys.transform }));
            freeTransform.insert(combine({ draw.state, draw.keys.material, draw.keys.textures }));
            freeTexture.insert(combine({ draw.state, draw.keys.material }));
            freeMaterial.insert(combine({ draw.state, draw.keys.textures }));
         }
         techniques.insert(technique);
         textures.insert(draw.keys.textures);
         materials.insert(draw.keys.material);
         transforms.insert(draw.keys.transform);
         states.insert(cmd->GetRenderState().m_state);
         prev = std::move(draw);
         hasPrev = true;
      }
      PLOGI << std::format("Batch stats: pass '{}' {}x{}: {} draws ({} opaque, {} transparent), {} k triangles, using {} shaders, {} materials, {} texture sets, {} positions, {} render states", pass->m_name,
         pass->m_rt->GetWidth(), pass->m_rt->GetHeight(), nDraws, nOpaque, nDraws - nOpaque, nIndices / 3000, techniques.size(), materials.size(), textures.size(), transforms.size(), states.size());
      PLOGI << std::format("Batch stats:    in the current order, draws needed if merging identical settings: {}, + different positions: {}, + different textures: {}, or different materials: {}",
         runSame, runTransform, runTexture, runMaterial);
      PLOGI << std::format("Batch stats:    opaque parts freely ordered ({} draws), draws needed if merging identical settings: {}, + different positions: {}, + different textures: {}, or different materials: {}",
         nOpaque, freeSame.size(), freeTransform.size(), freeTexture.size(), freeMaterial.size());
   }
   PLOGI << std::format("Batch stats: {} draws in {} passes, {} skipped as out of view, {} skipped as too faint", totalDraws, sortedPasses.size(), m_rd->m_frameSkippedParts.outOfView, m_rd->m_frameSkippedParts.faint);

   // What makes the materials different, for the biggest pass
   if (mainPass)
   {
      std::map<ShaderTechnique, std::pair<unsigned int, unsigned int>> transparents;
      for (const RenderCommand* const cmd : mainPass->m_commands)
         if (cmd->IsDrawCommand() && cmd->IsTransparent())
         {
            auto& [nDraws, nIndices] = transparents[cmd->GetShaderState()->GetTechnique()];
            nDraws++;
            nIndices += cmd->GetIndicesCount();
         }
      string kinds;
      for (const auto& [technique, count] : transparents)
         kinds += std::format("{}{} {} ({} k triangles)", kinds.empty() ? "" : ", ", Shader::GetTechniqueName(technique), count.first, count.second / 3000);
      PLOGI << "Batch stats: transparent parts of '" << mainPass->m_name << "': " << kinds;

      std::unordered_map<int, std::unordered_set<uint64_t>> values;
      vector<std::pair<ShaderUniform, uint64_t>> uniforms;
      for (const RenderCommand* const cmd : mainPass->m_commands)
         if (cmd->IsDrawCommand() && !cmd->IsTransparent())
         {
            uniforms.clear();
            cmd->GetShaderState()->GetBatchKeys(&uniforms);
            for (const auto& [uniform, hash] : uniforms)
               values[static_cast<int>(uniform)].insert(hash);
         }
      vector<std::pair<size_t, int>> sorted;
      for (const auto& [uniform, hashes] : values)
         if (hashes.size() > 1)
            sorted.emplace_back(hashes.size(), uniform);
      std::ranges::sort(sorted, std::greater<>());
      string text;
      for (const auto& [count, uniform] : sorted)
         text += std::format("{}{} {}", text.empty() ? "" : ", ", ShaderUniformDef::coreUniforms[uniform].name, count);
      PLOGI << "Batch stats: number of different values used by opaque parts of '" << mainPass->m_name << "': " << text;
   }
}

bool RenderFrame::Execute(const bool log)
{
   bool rendered = false;

   if (!m_beginOfFrameCmds.empty())
   {
      rendered = true;
      for (const auto& cmd : m_beginOfFrameCmds)
         cmd();
      m_beginOfFrameCmds.clear();
   }

   if (!m_passes.empty())
   {
      // Save render/shader states
      m_rd->CopyRenderAndShaderStates(true, *m_rdState);

      // Clear last render pass to avoid cross frame references
      for (RenderPass* pass : m_passes)
         pass->m_rt->m_lastRenderPass = nullptr;

      if (log)
      {
         PLOGI << "Rendering Frame";
         std::stringstream ss1;
         ss1 << "Submitted passes: [";
         for (RenderPass* pass : m_passes)
         {
            if (pass != m_passes[0])
               ss1 << ", ";
            ss1 << '\'' << pass->m_name << '\'';
            #ifdef LOG_PASS_SORTING
            std::stringstream ss;
            ss << "> Pass '" << pass->m_name << "' [RT=" << pass->m_rt->m_name << ", " << pass->m_commands.size() << " commands, Dependencies:";
            bool first = true;
            for (RenderPass* dep : pass->m_dependencies)
            {
               if (!first)
                  ss << ", ";
               first = false;
               ss << dep->m_name;
            }
            ss << ']';
            PLOGI << ss.str();
            #endif
         }
         PLOGI << ss1.str() << ']';
      }

      // Sort passes to satisfy dependencies, avoid useless render target switching, allow merging passes for better draw call sorting/batching, drop passes that do not contribute to the final pass
      vector<RenderPass*> sortedPasses; // FIXME use list since we are populating through insertions
      RenderPass* lastPass = m_passes.back();
      for (auto pass : m_passes) // Always keep renderpasses rendering to an output window framebuffer
         if (lastPass != pass && pass->m_rt->IsBackBuffer())
            lastPass->AddPrecursor(pass);
      SortPasses(m_passes.back(), sortedPasses);
      // Sort commands & split on command level dependencies (commands that needs a pass to be executed just before them, used for refracting parts that uses a screen copy just before using it as a shading texture)
      for (std::vector<RenderPass*>::iterator itPass = sortedPasses.begin(); itPass != sortedPasses.end(); ++itPass)
      {
         (*itPass)->SortCommands();
         for (std::vector<RenderCommand*>::iterator it = (*itPass)->m_commands.begin(); it != (*itPass)->m_commands.end(); ++it)
         {
            if ((*it)->m_dependency != nullptr && (*it)->m_dependency->m_sortKey == 0)
            { // [Warning, dependencies are not updated (not needed) making the log after sort incorrect]
               // Add the pass just before the rendercommand. Warning: this only supports the refraction use scheme where we add a single pass to perform the screen copy
               (*it)->m_dependency->m_sortKey = 1;
               RenderPass* const splitPass = AddPass((*itPass)->m_name + " [Split before " + (*it)->m_dependency->m_name + ']', (*itPass)->m_rt);
               splitPass->m_commands.insert(splitPass->m_commands.begin(), (*itPass)->m_commands.begin(), it);
               (*itPass)->m_commands.erase((*itPass)->m_commands.begin(), it);
               it = (*itPass)->m_commands.begin(); // Continue with remaining commands after split
               itPass = sortedPasses.insert(itPass, splitPass) + 1; // itPass points to the pass after the inserted pass (so the remaining part of the initial pass)
               vector<RenderPass*> subPasses;
               SortPasses((*it)->m_dependency, subPasses);
               for (RenderPass* subPass : subPasses)
                  itPass = sortedPasses.insert(itPass, subPass) + 1; // itPass points after the added dependency pass
            }
         }
      }

      if (log)
      {
         std::stringstream ss1;
         ss1 << "Sorted passes: [";
         for (RenderPass* pass : sortedPasses)
         {
            if (pass != sortedPasses[0])
               ss1 << ", ";
            ss1 << '\'' << pass->m_name << '\'';
            #ifdef LOG_PASS_SORTING
            std::stringstream ss;
            ss << "> Pass '" << pass->m_name << "' [RT=" << pass->m_rt->m_name << ", " << pass->m_commands.size() << " commands, Dependencies:";
            bool first = true;
            for (RenderPass* dep : pass->m_dependencies)
            {
               if (!first)
                  ss << ", ";
               first = false;
               ss << dep->m_name;
            }
            ss << ']';
            PLOGI << ss.str();
            #endif
         }
         PLOGI << ss1.str() << ']';
      }

      #if defined(ENABLE_DX9)
      CHECKD3D(m_rd->GetCoreDevice()->BeginScene());
      #endif

      #if defined(ENABLE_BGFX)
      const bool logStats = m_rd->m_logPerformanceDetails.exchange(false);
      if (logStats)
      {
         LogBatchStats(sortedPasses);
         m_rd->StartPassProfiling();
      }
      if (m_rd->m_logDraws.exchange(false))
         for (const RenderPass* const pass : sortedPasses)
         {
            PLOGI << std::format("DRAWLIST pass '{}' on '{}' {}x{}, area {} {} {} {}", pass->m_name, pass->m_rt->m_name, pass->m_rt->GetWidth(), pass->m_rt->GetHeight(), pass->m_areaOfInterest.x, pass->m_areaOfInterest.y, pass->m_areaOfInterest.z, pass->m_areaOfInterest.w);
            for (const RenderCommand* const cmd : pass->m_commands)
               if (cmd->IsDrawCommand())
               {
                  const std::shared_ptr<MeshBuffer> mesh = cmd->IsDrawMeshCommand() ? cmd->GetMeshBuffer() : nullptr;
                  PLOGI << std::format("DRAWLIST {} {} {} {:.0f} {}", cmd->IsTransparent() ? 'T' : 'O', Shader::GetTechniqueName(cmd->GetShaderState()->GetTechnique()), cmd->GetIndicesCount() / 3, cmd->GetDepth(), mesh ? mesh->m_name : "quad"s);
               }
         }
      m_rd->m_batchedLights = m_rd->m_lightBatches = 0;
      const uint64_t submitStart = usec();
      #endif

      for (RenderPass* pass : sortedPasses)
         rendered |= pass->Execute(log);

      #if defined(ENABLE_BGFX)
      if (logStats)
      {
         PLOGI << std::format("Batch stats: sending the frame to the graphics library took {:.2f} ms, {} lights merged in {} draws", static_cast<double>(usec() - submitStart) * 1e-3, m_rd->m_batchedLights, m_rd->m_lightBatches);
      }
      #endif

      #if defined(ENABLE_BGFX)
      #elif defined(ENABLE_OPENGL)
      if (rendered)
         glFlush(); // Push command queue to the GPU without blocking (tells the GPU that the render queue is ready to be executed)
      #elif defined(ENABLE_DX9)
      CHECKD3D(m_rd->GetCoreDevice()->EndScene());
      #endif

      // Recycle commands & passes
      for (RenderPass* pass : m_passes)
         pass->RecycleCommands(m_commandPool);
      m_passPool.insert(m_passPool.end(), m_passes.begin(), m_passes.end());
      m_passes.clear();

      // Restore render/shader states
      m_rd->CopyRenderAndShaderStates(false, *m_rdState);
   }

   // Commands may queue further commands while running (e.g. releasing a part defers its GPU resource destruction): run on a detached batch
   while (!m_endOfFrameCmds.empty())
   {
      rendered = true;
      vector<std::function<void()>> cmds;
      cmds.swap(m_endOfFrameCmds);
      for (const auto& cmd : cmds)
         cmd();
   }

   return rendered;
}

void RenderFrame::Discard()
{
   // Recycle commands & passes
   for (RenderPass* pass : m_passes)
   {
      pass->RecycleCommands(m_commandPool);
      pass->m_rt->m_lastRenderPass = nullptr;
   }
   m_passPool.insert(m_passPool.end(), m_passes.begin(), m_passes.end());
   m_passes.clear();
   m_endOfFrameCmds.clear();
}
