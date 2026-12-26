// license:GPLv3+

#pragma once

#include "InGameUIPage.h"
#include "ArcadeControllerView.h"

#ifdef ENABLE_XR

namespace VPX::InGameUI
{

// Guided setup of an arcade controller with holders for the VR controllers (X-Arcade Arcade2TV-XR), so that the virtual table is where the real
// controls are: the player puts both VR controllers in the holders, presses both flipper buttons, then adjusts the result if needed.
class ArcadeControllerPage final : public InGameUIPage
{
public:
   enum class Step
   {
      Detected, // Ask if this is an X-Arcade, as it can't be told apart from an XBox 360 controller
      Connect, // How to connect it, then the same
      Dock, // VR controllers in the holders, then both flipper buttons (or both triggers for other cabinets)
      Measure,
      Adjust,
      Inputs // Raw state of all the game controllers
   };

   explicit ArcadeControllerPage(Step step);

   void Close(bool isBackwardAnimation) override;
   void Render(float elapsedS) override;

   // This page has no item: it is driven by the raw state of the devices
   void BuildPage() override { }
   void SelectNextItem() override { }
   void SelectPrevItem() override { }
   void AdjustItem(float direction, bool isInitialPress) override { }
   void ResetToDefaults() override { }
   void ResetToStoredValues() override { }
   void Save() override { }

private:
   void SetStep(Step step);
   void Leave(); // Restore the state of the player
   void ShowRealRoom(bool enable, bool hideTable);
   void UseArcadeController();
   void Finish(const string& message);

   void UpdateDetected(ArcadeControllerView& view);
   void UpdateConnect(ArcadeControllerView& view);
   void UpdateDock(ArcadeControllerView& view);
   void UpdateMeasure(ArcadeControllerView& view, float elapsedS);
   void UpdateAdjust(ArcadeControllerView& view, float elapsedS);
   void RenderInputs() const;

   bool AreFlippersPressed() const;
   bool AreTriggersPressed() const;
   bool IsVRButtonPressed(uint16_t button) const;

   Step m_step;
   bool m_left = false;
   bool m_released = false; // Buttons must be released before they are used by the next step
   string m_warning;
   float m_time = 0.f;

   // Measure
   uint32_t m_measureStart = 0; // Not before, to let the player take the hands off
   uint32_t m_lastTracked = 0;
   int m_sampleCount = 0;
   Vertex3Ds m_sum[2];
   Vertex3Ds m_first[2];

   // State to restore
   bool m_wasRealRoom;
   bool m_placed = false;
   float m_prevOrientation, m_prevWidth, m_prevHeight, m_prevPitch, m_prevYaw;
   Vertex3Ds m_prevOffset;
};

}

#endif
