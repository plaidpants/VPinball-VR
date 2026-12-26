// license:GPLv3+

#include "core/stdafx.h"
#include "ArcadeControllerPage.h"

#ifdef ENABLE_XR

#include "core/VPApp.h"
#include "input/InputManager.h"
#include "renderer/Renderer.h"
#include "renderer/VRDevice.h"
#include "ui/live/LiveUI.h"

namespace VPX::InGameUI
{

// Ids of the VR controller elements (see XRInputHandler)
static constexpr uint16_t VR_X = 8, VR_A = 10, VR_LEFT_TRIGGER = 16, VR_RIGHT_TRIGGER = 17, VR_LEFT_Y = 21, VR_RIGHT_X = 22, VR_RIGHT_Y = 23;
// Ids of the X-Arcade elements (see SDLInputHandler)
static constexpr uint16_t ARCADE_L1 = 2, ARCADE_L4 = 0, ARCADE_L5 = 1, ARCADE_R2 = 11, ARCADE_R5 = 12, ARCADE_LEFT_FLIPPER = 9, ARCADE_RIGHT_FLIPPER = 10, ARCADE_L7 = 0x0204, ARCADE_L8 = 0x0205;

ArcadeControllerPage::ArcadeControllerPage(Step step)
   : InGameUIPage("X-Arcade"s, ""s, SaveMode::None)
   , m_step(step)
{
   const VRDevice* const vr = m_player->m_vrDevice;
   m_wasRealRoom = m_player->m_renderer->m_vrApplyColorKey;
   m_prevOrientation = vr->GetSceneOrientation();
   m_prevOffset = vr->GetSceneOffset();
   m_prevWidth = vr->GetLockbarWidth();
   m_prevHeight = vr->GetLockbarHeight();
   m_prevPitch = vr->GetTablePitch();
   m_prevYaw = vr->GetTableYaw();
   m_player->m_pininput.SetRawInputOnly(true);
   SetStep(step);
}

void ArcadeControllerPage::Close(bool isBackwardAnimation)
{
   if (!m_left && (m_step == Step::Detected || m_step == Step::Connect))
      m_player->m_pininput.DeclineArcadeController();
   Leave();
   InGameUIPage::Close(isBackwardAnimation);
}

void ArcadeControllerPage::Leave()
{
   if (m_left)
      return;
   m_left = true;
   VRDevice* const vr = m_player->m_vrDevice;
   vr->EnableControllerTracking(false);
   ShowRealRoom(m_wasRealRoom, false);
   m_player->m_pininput.SetRawInputOnly(false);
   if (m_placed) // Left without saving
   {
      vr->SetSceneOrientation(m_prevOrientation);
      vr->SetSceneOffset(m_prevOffset);
      vr->SetLockbarWidth(m_prevWidth);
      vr->SetLockbarHeight(m_prevHeight);
      vr->SetTablePitch(m_prevPitch);
      vr->SetTableYaw(m_prevYaw);
   }
}

void ArcadeControllerPage::Finish(const string& message)
{
   m_player->m_liveUI->HideUI();
   m_player->m_liveUI->PushNotification(message, 5000);
}

void ArcadeControllerPage::SetStep(Step step)
{
   m_step = step;
   m_released = false;
   const bool isPlacing = step == Step::Dock || step == Step::Measure;
   m_player->m_vrDevice->EnableControllerTracking(isPlacing);
   if (isPlacing || step == Step::Adjust)
      ShowRealRoom(true, isPlacing);
   if (step == Step::Measure)
   {
      m_sampleCount = 0;
      m_lastTracked = msec();
   }
}

// The device must be seen to put the VR controllers in its holders, then to compare it with the table
void ArcadeControllerPage::ShowRealRoom(bool enable, bool hideTable)
{
   VRDevice* const vr = m_player->m_vrDevice;
   const bool applied = vr->IsPassthroughSupported() && (vr->IsPassthroughEnabled() == enable || vr->SetPassthroughEnabled(enable));
   if (applied)
      m_player->m_renderer->m_vrApplyColorKey = enable;
   m_player->m_vrHideScene = hideTable && enable && applied;
}

bool ArcadeControllerPage::AreFlippersPressed() const
{
   const uint16_t device = m_player->m_pininput.GetArcadeController();
   if (device == InputManager::NoDevice)
      return false;
   const auto& state = m_player->m_pininput.GetRawState(device);
   return state.IsPressed(ARCADE_LEFT_FLIPPER) && state.IsPressed(ARCADE_RIGHT_FLIPPER);
}

bool ArcadeControllerPage::AreTriggersPressed() const
{
   const uint16_t device = m_player->m_pininput.GetVRControllerDevice();
   if (device == InputManager::NoDevice)
      return false;
   const auto& state = m_player->m_pininput.GetRawState(device);
   return state.GetAxis(VR_LEFT_TRIGGER) > 0.6f && state.GetAxis(VR_RIGHT_TRIGGER) > 0.6f;
}

bool ArcadeControllerPage::IsVRButtonPressed(uint16_t button) const
{
   const uint16_t device = m_player->m_pininput.GetVRControllerDevice();
   return device != InputManager::NoDevice && m_player->m_pininput.GetRawState(device).IsPressed(button);
}

void ArcadeControllerPage::UseArcadeController()
{
   m_player->m_pininput.ApplyArcadeControllerLayout(m_player->m_pininput.GetArcadeController());
   // Position of the holders relative to the front of the device, and width of the device relative to the distance between the holders
   Settings& settings = g_app->m_settings;
   if (settings.GetPlayerVR_ControllerCabYOffset() == 0.f && settings.GetPlayerVR_ControllerLockbarScale() == 1.f)
   {
      settings.SetPlayerVR_ControllerCabYOffset(-22.5f, false);
      settings.SetPlayerVR_ControllerLockbarScale(1.66f, false);
   }
   SetStep(Step::Dock);
}

void ArcadeControllerPage::Render(float elapsedS)
{
   m_openAnimPos = m_openAnimTarget; // No sliding, the player looks at the device
   if (!IsActive() || m_left)
      return;
   m_time += elapsedS;

   const ImGuiIO& io = ImGui::GetIO();
   const float size = min(io.DisplaySize.x, io.DisplaySize.y);
   ImGui::SetNextWindowBgAlpha(m_player->m_renderer->m_vrApplyColorKey ? 1.f : 0.95f);
   ImGui::SetNextWindowPos(ImVec2(0.5f * io.DisplaySize.x, 0.5f * io.DisplaySize.y), 0, ImVec2(0.5f, 0.5f));
   ImGui::SetNextWindowSize(ImVec2(0.30f * size, 0.27f * size));
   ImGui::Begin("ArcadeController", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs);
   if (m_step == Step::Inputs)
      RenderInputs();
   else
   {
      // Buttons are only used once released since the previous step
      if (!m_released && !AreFlippersPressed() && !AreTriggersPressed() && !IsVRButtonPressed(VR_A) && !IsVRButtonPressed(VR_X))
         m_released = true;

      ArcadeControllerView view;
      view.time = m_time;
      if (const uint16_t device = m_player->m_pininput.GetArcadeController(); device != InputManager::NoDevice)
      {
         const auto& state = m_player->m_pininput.GetRawState(device);
         view.leftFlipper = state.IsPressed(ARCADE_LEFT_FLIPPER);
         view.rightFlipper = state.IsPressed(ARCADE_RIGHT_FLIPPER);
      }
      switch (m_step)
      {
      case Step::Detected: UpdateDetected(view); break;
      case Step::Connect: UpdateConnect(view); break;
      case Step::Dock: UpdateDock(view); break;
      case Step::Measure: UpdateMeasure(view, elapsedS); break;
      case Step::Adjust: UpdateAdjust(view, elapsedS); break;
      case Step::Inputs: break;
      }
      if (view.warning.empty())
         view.warning = m_warning;
      view.Draw(ImGui::GetFont(), ImGui::GetFontSize());
   }
   ImGui::End();
}

void ArcadeControllerPage::UpdateDetected(ArcadeControllerView& view)
{
   view.title = "Is this an X-Arcade?"s;
   view.lines = {
      { ArcadeControllerView::Check::None, "A game controller is connected. If it is an X-Arcade Arcade2TV-XR, it can be used to play, with the table placed on it."s },
      { ArcadeControllerView::Check::None, "Press both flipper buttons, on its sides, to set it up."s },
   };
   view.showDevice = true;
   view.highlightFlippers = true;
   view.footer = "On the VR controllers   A: set it up   B: not now   X: never ask for this one"s;

   InputManager& input = m_player->m_pininput;
   const uint16_t device = input.GetArcadeController();
   if (device == InputManager::NoDevice)
   {
      SetStep(Step::Connect);
      return;
   }
   if (!m_released)
      return;
   if (AreFlippersPressed() || IsVRButtonPressed(VR_A))
      UseArcadeController();
   else if (IsVRButtonPressed(VR_X))
   {
      if (const auto id = Settings::GetRegistry().GetPropertyId("Input"s, "Device." + input.GetDeviceSettingId(device) + ".NoAutoLayout"); id.has_value())
         g_app->m_settings.Set(id.value(), true, false);
      Finish("To set it up later: menu, VR Settings, Set up X-Arcade"s);
   }
}

void ArcadeControllerPage::UpdateConnect(ArcadeControllerView& view)
{
   if (m_player->m_pininput.GetArcadeController() != InputManager::NoDevice)
   {
      UpdateDetected(view);
      return;
   }
   view.title = "Connect the X-Arcade"s;
   view.lines = {
      { ArcadeControllerView::Check::Todo, "Power it with its USB-C cable. Do not connect it to a computer."s },
      { ArcadeControllerView::Check::Todo, "Plug its wireless dongle in the headset."s },
      { ArcadeControllerView::Check::Todo, "Use its MODE button until the light blinks PURPLE (pinball mode). Try a short press, or hold it for 5 seconds."s },
      { ArcadeControllerView::Check::None, "Waiting for it"s + string(1 + static_cast<int>(m_time * 2.f) % 3, '.') },
   };
   view.warning = "Red is the keyboard mode used by other pinball games: it is not detected here."s;
   view.footer = "On the VR controllers   B: leave"s;
}

void ArcadeControllerPage::UpdateDock(ArcadeControllerView& view)
{
   const bool hasArcade = m_player->m_pininput.GetArcadeController() != InputManager::NoDevice;
   VRDevice::ControllerPose left, right;
   m_player->m_vrDevice->GetControllerPoses(left, right);
   const Vertex3Ds axis = right.position - left.position;
   const float distance = 100.f * axis.Length();
   const bool bothSeen = left.tracked && right.tracked;
   const bool swapped = bothSeen && m_player->m_vrDevice->AreControllersSwapped();
   const bool isLevel = fabsf(axis.y) < 0.08f;
   const bool isPlaced = bothSeen && !swapped && isLevel && 20.f < distance && distance < 100.f;

   view.title = "Place the table"s;
   view.subtitle = "Step 1 of 2"s;
   view.lines = {
      { isPlaced ? ArcadeControllerView::Check::Done : ArcadeControllerView::Check::Todo,
         hasArcade ? "Put both VR controllers in the holders of the X-Arcade, pushed all the way down."s : "Put both VR controllers in the holders of your cabinet, or level on both sides of its front."s },
      { ArcadeControllerView::Check::Todo, hasArcade ? "Then press BOTH flipper buttons, on the sides of the X-Arcade."s : "Then pull BOTH triggers, and take your hands off."s },
   };
   view.showDevice = hasArcade;
   view.leftDocked = left.tracked && !swapped;
   view.rightDocked = right.tracked && !swapped;
   view.highlightHolders = true;
   view.highlightFlippers = isPlaced;
   if (!bothSeen)
      view.warning = !left.tracked && !right.tracked ? "The headset does not see the controllers. Press a button on each to wake them up."s
         : !left.tracked                             ? "The headset does not see the left controller. Press one of its buttons to wake it up."s
                                                     : "The headset does not see the right controller. Press one of its buttons to wake it up."s;
   else if (swapped)
      view.warning = "The left controller goes in the left holder, and the right one in the right holder."s;
   else if (!isLevel || distance <= 20.f || distance >= 100.f)
      view.warning = "The controllers are not at the same height, or not in the holders yet."s;
   view.footer = hasArcade ? "No reaction to the flipper buttons? Pull both triggers instead.   B: leave"s : "B: leave"s;

   if (!m_released || !bothSeen)
      return;
   const bool triggers = AreTriggersPressed();
   if (!triggers && !AreFlippersPressed())
      return;
   if (!isPlaced && !triggers) // With the triggers there is still time to put them in place
      return;
   m_warning.clear();
   SetStep(Step::Measure);
   m_measureStart = msec() + (triggers ? 5000 : 0);
}

void ArcadeControllerPage::UpdateMeasure(ArcadeControllerView& view, float elapsedS)
{
   constexpr int neededSamples = 40;
   const uint32_t now = msec();
   const bool waiting = static_cast<int32_t>(m_measureStart - now) > 0;
   view.title = "Do not touch the controllers"s;
   view.subtitle = "Step 1 of 2"s;
   view.lines = { { ArcadeControllerView::Check::None,
      waiting ? std::format("Put them in place and take your hands off: {}", 1 + (m_measureStart - now) / 1000) : "Measuring their position..."s } };
   view.showDevice = m_player->m_pininput.GetArcadeController() != InputManager::NoDevice;
   view.highlightHolders = true;
   view.leftDocked = view.rightDocked = true;
   view.progress = static_cast<float>(m_sampleCount) / static_cast<float>(neededSamples);

   VRDevice::ControllerPose poses[2];
   m_player->m_vrDevice->GetControllerPoses(poses[0], poses[1]);
   if (waiting || (poses[0].tracked && poses[1].tracked))
      m_lastTracked = now;
   else
   {
      if (now - m_lastTracked > 1500)
      {
         m_warning = "A controller fell asleep. Press one of its buttons, put it back and try again."s;
         SetStep(Step::Dock);
      }
      return;
   }
   if (waiting)
      return;
   if (m_sampleCount == 0)
   {
      for (int hand = 0; hand < 2; hand++)
      {
         m_first[hand] = poses[hand].position;
         m_sum[hand] = Vertex3Ds { 0.f, 0.f, 0.f };
      }
   }
   for (int hand = 0; hand < 2; hand++)
      if ((poses[hand].position - m_first[hand]).Length() > 0.01f)
      {
         m_sampleCount = 0; // Still moving
         return;
      }
   for (int hand = 0; hand < 2; hand++)
      m_sum[hand] += poses[hand].position;
   m_sampleCount++;
   if (m_sampleCount < neededSamples)
      return;

   const float scale = 1.f / static_cast<float>(m_sampleCount);
   const Vertex3Ds left = m_sum[0] * scale;
   const Vertex3Ds right = m_sum[1] * scale;
   if (const float distance = 100.f * (right - left).Length(); distance < 20.f || distance > 100.f || m_player->m_vrDevice->AreControllersSwapped())
   {
      m_warning = "The controllers were not in the holders. Please try again."s;
      SetStep(Step::Dock);
      return;
   }
   VRDevice* const vr = m_player->m_vrDevice;
   vr->SetTablePitch(0.f);
   vr->SetTableYaw(0.f);
   vr->PlaceTableFromControllers(left, right);
   m_placed = true;
   PLOGI << std::format("Table placed from the controllers: left ({:.3f}, {:.3f}, {:.3f}), right ({:.3f}, {:.3f}, {:.3f}), distance {:.1f} cm. Result: width {:.1f}, height {:.1f}, offset {:.1f}, {:.1f}, angle {:.1f}", left.x, left.y,
      left.z, right.x, right.y, right.z, 100.f * (right - left).Length(), vr->GetLockbarWidth(), vr->GetLockbarHeight(), vr->GetSceneOffset().x, vr->GetSceneOffset().y, vr->GetSceneOrientation());
   SetStep(Step::Adjust);
}

void ArcadeControllerPage::UpdateAdjust(ArcadeControllerView& view, float elapsedS)
{
   VRDevice* const vr = m_player->m_vrDevice;
   InputManager& input = m_player->m_pininput;
   const uint16_t arcade = input.GetArcadeController();
   const bool hasArcade = arcade != InputManager::NoDevice;

   view.title = "Does the table match?"s;
   view.subtitle = "Step 2 of 2"s;
   view.lines = {
      { ArcadeControllerView::Check::None, hasArcade ? "Look down at the X-Arcade. Adjust the table if needed, then press BOTH flipper buttons to save."s : "Adjust the table if needed, then pull BOTH triggers to save."s },
      { ArcadeControllerView::Check::None, std::format("Height {:.0f} cm, width {:.0f} cm", vr->GetLockbarHeight(), vr->GetLockbarWidth()) },
   };
   view.footer = hasArcade ? "On the VR controllers   sticks: adjust   B: cancel"s : "Left stick: height   Right stick: distance and width   A: place it again   B: cancel"s;
   if (hasArcade)
   {
      view.showDevice = true;
      view.highlightFlippers = true;
      view.buttonLabels = { { "L1", "Higher" }, { "L4", "Lower" }, { "R2", "Farther" }, { "R5", "Closer" }, { "L7", "Width -" }, { "L8", "Width +" }, { "L5", "Redo" } };
   }

   float higher = 0.f, closer = 0.f, wider = 0.f;
   if (hasArcade)
   {
      const auto& state = input.GetRawState(arcade);
      const auto pressed = [&](const uint16_t id) { return state.IsPressed(id) ? 1.f : 0.f; };
      const auto triggered = [&](const uint16_t id) { return state.GetAxis(id) > 0.5f ? 1.f : 0.f; };
      higher = pressed(ARCADE_L1) - pressed(ARCADE_L4);
      closer = pressed(ARCADE_R5) - pressed(ARCADE_R2);
      wider = triggered(ARCADE_L8) - triggered(ARCADE_L7);
   }
   if (const uint16_t device = input.GetVRControllerDevice(); device != InputManager::NoDevice)
   {
      const auto& state = input.GetRawState(device);
      const auto stick = [&](const uint16_t id) { const float v = state.GetAxis(id); return fabsf(v) > 0.3f ? v : 0.f; };
      higher += stick(VR_LEFT_Y);
      closer -= stick(VR_RIGHT_Y);
      wider += stick(VR_RIGHT_X);
   }
   const float step = 4.f * min(elapsedS, 0.1f); // Centimeters
   if (higher != 0.f)
      vr->SetLockbarHeight(clamp(vr->GetLockbarHeight() + higher * step, 20.f, 200.f));
   if (closer != 0.f)
      vr->OffsetTable(0.f, -closer * step, 0.f);
   if (wider != 0.f)
      vr->SetLockbarWidth(clamp(vr->GetLockbarWidth() + wider * step, 20.f, 150.f));

   if (!m_released)
      return;
   if ((hasArcade && input.GetRawState(arcade).IsPressed(ARCADE_L5)) || (!hasArcade && IsVRButtonPressed(VR_A)))
      SetStep(Step::Dock);
   else if (AreFlippersPressed() || AreTriggersPressed())
   {
      vr->SaveArcadePlacement();
      m_placed = false; // Keep it
      Finish(hasArcade ? "Position saved for all tables.\nTo place the table again: middle button of the left group, or the menu"s : "Position saved for all tables"s);
   }
}

void ArcadeControllerPage::RenderInputs() const
{
   InputManager& input = m_player->m_pininput;
   ImGui::PushTextWrapPos(0.f);
   ImGui::TextUnformatted("Test of game controllers");
   ImGui::Separator();
   bool found = false;
   for (const uint16_t device : input.GetAllDevices())
   {
      const auto type = input.GetDeviceType(device);
      if (!input.IsDeviceConnected(device) || (type != InputManager::DeviceType::Joystick && type != InputManager::DeviceType::Keyboard))
         continue;
      const auto& state = input.GetRawState(device);
      if (type == InputManager::DeviceType::Keyboard && state.buttons.empty())
         continue;
      found = true;
      ImGui::Text("%s%s", input.GetDeviceName(device).c_str(), input.IsDeviceMapped(device) ? "" : " (not used)");
      string pressed;
      for (const auto& [id, isPressed] : state.buttons)
         if (isPressed)
            pressed += std::format("{}[{}] {}", pressed.empty() ? "" : ", ", id, type == InputManager::DeviceType::Keyboard ? string(SDL_GetScancodeName(static_cast<SDL_Scancode>(id))) : input.GetDeviceElementName(device, id));
      ImGui::Text("Pressed: %s", pressed.empty() ? "-" : pressed.c_str());
      for (const auto& [id, value] : state.axes)
      {
         ImGui::ProgressBar(0.5f * (value + 1.f), ImVec2(0.3f * ImGui::GetContentRegionAvail().x, ImGui::GetTextLineHeight()), "");
         ImGui::SameLine();
         ImGui::Text("%+.2f  [%d] %s", value, static_cast<int>(id), input.GetDeviceElementName(device, id).c_str());
      }
      ImGui::Separator();
   }
   if (!found)
      ImGui::TextUnformatted("No input received yet. Press some buttons.");
   ImGui::TextDisabled("On the VR controllers   B: leave");
   ImGui::PopTextWrapPos();
}

}

#endif
