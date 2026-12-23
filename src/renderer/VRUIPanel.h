// license:GPLv3+

#pragma once

// Placement of the 2D UI in VR, as a flat panel in the tracking space (meters, right handed, Y up, -Z forward).
// All matrices use the row vector convention (v * M), like the rest of the renderer.
class VRUIPanel final
{
public:
   // Head and eyes state for the frame being rendered
   struct HeadState
   {
      Matrix3D m_view[2]; // tracking space to eye
      Matrix3D m_proj[2]; // eye to clip
      Vertex3Ds m_position; // point between the eyes
      Vertex3Ds m_forward; // unit gaze direction
      Vertex3Ds m_up; // unit head up direction
      float m_tanWidth; // width of an eye field of view, at 1 meter
   };

   // Compute the matrices from UI pixels (origin top left, Y down) to clip space.
   // Interactive UI is left where it was opened, other overlays (notifications, FPS,...) follow the head.
   void Update(const HeadState& head, const bool interactive, const float uiWidth, const float uiHeight, Matrix3D uiToClip[2])
   {
      if (interactive)
      {
         if (!m_anchored || IsLost(head))
            Anchor(head);
      }
      else
      {
         m_anchored = false;
         m_right = Cross(head.m_forward, head.m_up);
         m_up = head.m_up;
         m_center = head.m_position + head.m_forward * OverlayDistance;
      }

      const float distance = interactive ? MenuDistance : OverlayDistance;
      const float metersPerPixel = (interactive ? MenuMagnification : 1.f) * distance * head.m_tanWidth / uiWidth;
      const Vertex3Ds dx = m_right * metersPerPixel;
      const Vertex3Ds dy = m_up * -metersPerPixel;
      const Vertex3Ds origin = m_center - dx * (0.5f * uiWidth) - dy * (0.5f * uiHeight);
      const Vertex3Ds normal = Cross(m_right, m_up);
      const Matrix3D uiToTracking {
         dx.x, dx.y, dx.z, 0.f, //
         dy.x, dy.y, dy.z, 0.f, //
         normal.x, normal.y, normal.z, 0.f, //
         origin.x, origin.y, origin.z, 1.f };
      for (int eye = 0; eye < 2; eye++)
         uiToClip[eye] = uiToTracking * head.m_view[eye] * head.m_proj[eye];
   }

   static constexpr float MenuDistance = 1.0f; // in front of the table, which is further away in the allowed pitch range
   static constexpr float OverlayDistance = 1.5f;
   static constexpr float MenuMagnification = 1.2f;

private:
   static Vertex3Ds Cross(const Vertex3Ds& a, const Vertex3Ds& b) { return Vertex3Ds { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
   static float Dot(const Vertex3Ds& a, const Vertex3Ds& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

   // Place the panel in front of the user, facing it, without roll and not too far down since players mostly look down at the playfield
   void Anchor(const HeadState& head)
   {
      // When looking almost straight up or down, the heading is given by the top of the head
      const bool steep = fabsf(head.m_forward.y) > 0.95f;
      const float upSign = head.m_forward.y > 0.f ? -1.f : 1.f;
      const float hx = steep ? upSign * head.m_up.x : head.m_forward.x;
      const float hz = steep ? upSign * head.m_up.z : head.m_forward.z;
      const float yaw = atan2f(hx, -hz);
      constexpr float degToRad = 3.14159265f / 180.f;
      const float pitch = min(max(asinf(min(max(head.m_forward.y, -1.f), 1.f)), -25.f * degToRad), 15.f * degToRad);
      const Vertex3Ds forward { sinf(yaw) * cosf(pitch), sinf(pitch), -cosf(yaw) * cosf(pitch) };
      m_right = Vertex3Ds { cosf(yaw), 0.f, sinf(yaw) };
      m_up = Cross(m_right, forward);
      m_center = head.m_position + forward * MenuDistance;
      m_anchored = true;
   }

   // Bring the panel back if it can't be reached anymore: headset recentered, user walked away or turned around
   bool IsLost(const HeadState& head) const
   {
      const Vertex3Ds toPanel = m_center - head.m_position;
      const float distance = sqrtf(Dot(toPanel, toPanel));
      if (distance < 0.35f || distance > 2.5f)
         return true;
      const float headingLength = sqrtf(head.m_forward.x * head.m_forward.x + head.m_forward.z * head.m_forward.z);
      const float panelLength = sqrtf(toPanel.x * toPanel.x + toPanel.z * toPanel.z);
      if (headingLength < 0.3f || panelLength < 0.1f) // Looking straight up or down: no meaningful heading
         return false;
      const float cosHeading = (toPanel.x * head.m_forward.x + toPanel.z * head.m_forward.z) / (headingLength * panelLength);
      return cosHeading < 0.26f; // More than 75 degrees sideways
   }

   bool m_anchored = false;
   Vertex3Ds m_center;
   Vertex3Ds m_right;
   Vertex3Ds m_up;
};
