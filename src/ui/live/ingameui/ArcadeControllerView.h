// license:GPLv3+

#pragma once

#include "imgui/imgui.h"

#include <cmath>
#include <string>
#include <vector>

namespace VPX::InGameUI
{

// Drawing of the instructions of ArcadeControllerPage in the current window, without any dependency on the player
struct ArcadeControllerView
{
   enum class Check { None, Todo, Done };
   struct Line
   {
      Check check;
      std::string text;
   };

   std::string title;
   std::string subtitle; // Step count
   std::vector<Line> lines;
   std::string warning;
   std::string footer;
   float progress = -1.f; // Bar shown from 0 to 1
   bool showDevice = false;
   bool leftDocked = false, rightDocked = false; // Position of the VR controller is known
   bool leftFlipper = false, rightFlipper = false; // Pressed
   bool highlightHolders = false, highlightFlippers = false;
   std::vector<std::pair<std::string, std::string>> buttonLabels; // Buttons used by this step: position and use, like { "L1", "Higher" }
   float time = 0.f; // Seconds, for the blinking of what has to be used

   void Draw(ImFont* const font, const float fontSize) const
   {
      const float width = ImGui::GetContentRegionAvail().x;
      ImGui::PushFont(font, fontSize * 1.35f);
      ImGui::TextUnformatted(title.c_str());
      ImGui::PopFont();
      if (!subtitle.empty())
      {
         ImGui::SameLine(ImGui::GetCursorPosX() + width - ImGui::CalcTextSize(subtitle.c_str()).x);
         ImGui::TextDisabled("%s", subtitle.c_str());
      }
      ImGui::Separator();
      ImGui::Spacing();

      for (const Line& line : lines)
      {
         const float lineHeight = ImGui::GetTextLineHeight();
         const float indent = line.check == Check::None ? 0.f : 1.7f * lineHeight;
         if (line.check != Check::None)
            DrawCheck(ImGui::GetCursorScreenPos(), lineHeight, line.check == Check::Done);
         if (indent > 0.f)
            ImGui::Indent(indent);
         ImGui::PushTextWrapPos(0.f);
         ImGui::TextUnformatted(line.text.c_str());
         ImGui::PopTextWrapPos();
         if (indent > 0.f)
            ImGui::Unindent(indent);
         ImGui::Spacing();
      }

      if (showDevice)
      {
         const float reserved = (warning.empty() ? 0.f : 2.f) * ImGui::GetTextLineHeightWithSpacing() + (footer.empty() ? 0.f : 2.2f) * ImGui::GetTextLineHeightWithSpacing()
            + (progress >= 0.f ? 1.5f * ImGui::GetTextLineHeightWithSpacing() : 0.f);
         const float height = std::max(ImGui::GetContentRegionAvail().y - reserved, 4.f * ImGui::GetTextLineHeight());
         const float unit = std::min(width / 112.f, height / 74.f);
         const ImVec2 pos = ImGui::GetCursorScreenPos();
         DrawDevice(ImVec2(pos.x + 0.5f * (width - 100.f * unit), pos.y + 1.f * unit), unit, font);
         ImGui::Dummy(ImVec2(width, 74.f * unit));
      }

      if (progress >= 0.f)
         ImGui::ProgressBar(progress, ImVec2(-FLT_MIN, 0.8f * ImGui::GetTextLineHeight()), "");
      if (!warning.empty())
      {
         ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 170, 60, 255));
         ImGui::PushTextWrapPos(0.f);
         ImGui::TextUnformatted(warning.c_str());
         ImGui::PopTextWrapPos();
         ImGui::PopStyleColor();
      }
      if (!footer.empty())
      {
         ImGui::PushTextWrapPos(0.f);
         ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
         ImGui::TextUnformatted(footer.c_str());
         ImGui::PopStyleColor();
         ImGui::PopTextWrapPos();
      }
   }

private:
   static constexpr ImU32 Green = IM_COL32(70, 215, 110, 255);
   static constexpr ImU32 Grey = IM_COL32(150, 150, 160, 255);

   static void DrawCheck(const ImVec2& pos, const float size, const bool done)
   {
      ImDrawList* const list = ImGui::GetWindowDrawList();
      const ImVec2 center(pos.x + 0.5f * size, pos.y + 0.5f * size);
      const float radius = 0.5f * size;
      if (!done)
      {
         list->AddCircle(center, 0.85f * radius, Grey, 0, 0.12f * size);
         return;
      }
      list->AddCircleFilled(center, radius, Green);
      const ImVec2 points[3] = { ImVec2(center.x - 0.5f * radius, center.y), ImVec2(center.x - 0.1f * radius, center.y + 0.42f * radius), ImVec2(center.x + 0.52f * radius, center.y - 0.4f * radius) };
      list->AddPolyline(points, 3, IM_COL32(15, 40, 20, 255), 0, 0.14f * size);
   }

   ImU32 Highlight(const bool done) const { return done ? Green : ImGui::GetColorU32(ImVec4(1.f, 0.75f, 0.2f, 0.65f + 0.35f * sinf(6.f * time))); }

   // Top view of an Arcade2TV-XR, 100 x 72 units: shelf with the holders at the back, controls at the front
   void DrawDevice(const ImVec2& origin, const float unit, ImFont* const font) const
   {
      ImDrawList* const list = ImGui::GetWindowDrawList();
      const auto at = [&](const float x, const float y) { return ImVec2(origin.x + x * unit, origin.y + y * unit); };
      const auto text = [&](const ImVec2& center, const float size, const ImU32 color, const std::string& value)
      {
         const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.f, value.c_str());
         list->AddText(font, size, ImVec2(center.x - 0.5f * extent.x, center.y - 0.5f * extent.y), color, value.c_str());
      };

      // Body
      list->AddQuadFilled(at(10.f, 0.f), at(90.f, 0.f), at(94.f, 27.f), at(6.f, 27.f), IM_COL32(92, 94, 108, 255));
      list->AddRectFilled(at(3.f, 28.f), at(97.f, 70.f), IM_COL32(70, 72, 84, 255), 4.f * unit);
      for (const float x : { 38.f, 62.f })
      {
         list->AddCircleFilled(at(x, 13.5f), 9.f * unit, IM_COL32(120, 122, 136, 255));
         list->AddCircleFilled(at(x, 13.5f), 7.f * unit, IM_COL32(30, 31, 38, 255));
      }

      // Holders of the VR controllers
      for (const bool right : { false, true })
      {
         const bool docked = right ? rightDocked : leftDocked;
         const float x = right ? 81.f : 19.f;
         list->AddRectFilled(at(x - 7.5f, 3.f), at(x + 7.5f, 24.f), IM_COL32(42, 43, 52, 255), 2.f * unit);
         if (highlightHolders)
         {
            const ImU32 color = Highlight(docked);
            list->AddRect(at(x - 7.5f, 3.f), at(x + 7.5f, 24.f), color, 2.f * unit, 0, 1.2f * unit);
            // VR controller seen from above
            list->AddCircle(at(x, 10.5f), 5.f * unit, color, 0, 1.4f * unit);
            list->AddRectFilled(at(x - 2.f, 14.5f), at(x + 2.f, 23.f), color, 2.f * unit);
            text(at(x, 9.f), 5.f * unit, color, right ? "R" : "L");
         }
      }

      // Controls
      const auto label = [&](const std::string& name) -> const std::string*
      {
         for (const auto& [button, use] : buttonLabels)
            if (button == name)
               return &use;
         return nullptr;
      };
      const auto button = [&](const std::string& name, const float x, const float y)
      {
         const std::string* const use = label(name);
         list->AddCircleFilled(at(x, y), 3.3f * unit, use ? Highlight(false) : IM_COL32(120, 48, 52, 255));
         if (use)
            text(at(x, y + 5.3f), 3.1f * unit, IM_COL32(255, 235, 190, 255), *use);
      };
      for (const float x : { 11.f, 63.f })
         list->AddCircleFilled(at(x, 45.f), 4.f * unit, IM_COL32(150, 50, 52, 255));
      list->AddCircleFilled(at(50.f, 49.f), 5.5f * unit, IM_COL32(200, 205, 215, 255));
      button("L1", 21.5f, 36.f);
      button("L2", 30.f, 36.f);
      button("L3", 38.5f, 36.f);
      button("L4", 21.5f, 48.5f);
      button("L5", 30.f, 48.5f);
      button("L6", 38.5f, 48.5f);
      button("L7", 17.5f, 61.f);
      button("L8", 28.f, 61.f);
      button("R1", 73.5f, 36.f);
      button("R2", 82.f, 36.f);
      button("R3", 90.5f, 36.f);
      button("R4", 73.5f, 48.5f);
      button("R5", 82.f, 48.5f);
      button("R6", 90.5f, 48.5f);
      button("R7", 71.f, 61.f);
      button("R8", 81.5f, 61.f);

      // Flipper buttons on the sides
      for (const bool right : { false, true })
      {
         const float x = right ? 97.f : 0.f;
         const ImU32 color = highlightFlippers ? Highlight(right ? rightFlipper : leftFlipper) : IM_COL32(120, 48, 52, 255);
         list->AddRectFilled(at(x, 36.f), at(x + 3.f, 46.f), color, 1.f * unit);
         if (highlightFlippers)
         { // Arrow
            const float tip = right ? 101.f : -1.f;
            const float dir = right ? 1.f : -1.f;
            list->AddTriangleFilled(at(tip, 41.f), at(tip + dir * 4.f, right ? 44.f : 38.f), at(tip + dir * 4.f, right ? 38.f : 44.f), color);
         }
      }
   }
};

}
