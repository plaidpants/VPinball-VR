// license:GPLv3+

#pragma once

#if defined(ENABLE_XR)
   #include "bx/platform.h"

   #if defined(__ANDROID__) && BX_PLATFORM_WINDOWS
      // Our setup may lead to this incorrect double definition, so fix it
      #undef BX_PLATFORM_WINDOWS
      #define BX_PLATFORM_WINDOWS 0
      #undef BX_PLATFORM_ANDROID
      #define BX_PLATFORM_ANDROID 1
   #endif

   #if BX_PLATFORM_WINDOWS
      #define XR_USE_PLATFORM_WIN32
      #define XR_USE_GRAPHICS_API_VULKAN
      #define XR_USE_GRAPHICS_API_OPENGL
      #define XR_USE_GRAPHICS_API_OPENGL_ES
      #define XR_USE_GRAPHICS_API_D3D11
      #define XR_USE_GRAPHICS_API_D3D12
      #define VK_USE_PLATFORM_WIN32_KHR
   #elif BX_PLATFORM_ANDROID
      #define XR_USE_TIMESPEC
      #define XR_USE_PLATFORM_ANDROID
      #define XR_USE_GRAPHICS_API_VULKAN
      //#define XR_USE_GRAPHICS_API_OPENGL_ES
   #endif


   // OpenXR Dependencies

   #ifdef XR_USE_PLATFORM_ANDROID
   #include <android/native_window.h>
   #include <android/window.h>
   #include <android/native_window_jni.h>
   #endif  // XR_USE_PLATFORM_ANDROID

   #ifdef XR_USE_PLATFORM_WIN32

   #include <winapifamily.h>
   #if !(WINAPI_FAMILY_PARTITION(WINAPI_PARTITION_DESKTOP | WINAPI_PARTITION_SYSTEM))
   // Enable desktop partition APIs, such as RegOpenKeyEx, LoadLibraryEx, PathFileExists etc.
   #undef WINAPI_PARTITION_DESKTOP
   #define WINAPI_PARTITION_DESKTOP 1
   #endif

   #ifndef NOMINMAX
   #define NOMINMAX
   #endif  // !NOMINMAX

   #ifndef WIN32_LEAN_AND_MEAN
   #define WIN32_LEAN_AND_MEAN
   #endif  // !WIN32_LEAN_AND_MEAN

   #include <windows.h>
   #include <unknwn.h>

   #endif  // XR_USE_PLATFORM_WIN32

   #ifdef XR_USE_GRAPHICS_API_D3D11
   #include <d3d11.h>
   #endif  // XR_USE_GRAPHICS_API_D3D11

   #ifdef XR_USE_GRAPHICS_API_D3D12
   #include <d3d12.h>
   #endif  // XR_USE_GRAPHICS_API_D3D12

   #ifdef XR_USE_PLATFORM_XLIB
   #include <X11/Xlib.h>
   #include <X11/Xutil.h>
   #endif  // XR_USE_PLATFORM_XLIB

   #ifdef XR_USE_PLATFORM_XCB
   #include <xcb/xcb.h>
   #endif  // XR_USE_PLATFORM_XCB

   #ifdef XR_USE_GRAPHICS_API_OPENGL
   #if defined(XR_USE_PLATFORM_XLIB) || defined(XR_USE_PLATFORM_XCB)
   #include <GL/glx.h>
   #endif  // (XR_USE_PLATFORM_XLIB || XR_USE_PLATFORM_XCB)
   #ifdef XR_USE_PLATFORM_XCB
   #include <xcb/glx.h>
   #endif  // XR_USE_PLATFORM_XCB
   #ifdef XR_USE_PLATFORM_MACOS
   #include <OpenCL/cl_gl_ext.h>
   #endif  // XR_USE_PLATFORM_MACOS
   #endif  // XR_USE_GRAPHICS_API_OPENGL

   #ifdef XR_USE_GRAPHICS_API_OPENGL_ES
   #include <SDL3/SDL_egl.h>
   #endif  // XR_USE_GRAPHICS_API_OPENGL_ES

   #ifdef XR_USE_GRAPHICS_API_VULKAN
   #include <vulkan/vulkan.h>
   #ifdef XR_USE_PLATFORM_ANDROID
   #include <vulkan/vulkan_android.h>
   #endif  // XR_USE_PLATFORM_ANDROID
   #endif  // XR_USE_GRAPHICS_API_VULKAN

   #ifdef XR_USE_PLATFORM_WAYLAND
   #include "wayland-client.h"
   #endif  // XR_USE_PLATFORM_WAYLAND

   #ifdef XR_USE_PLATFORM_EGL
   #include <EGL/egl.h>
   #endif  // XR_USE_PLATFORM_EGL

   #if defined(XR_USE_PLATFORM_XLIB) || defined(XR_USE_PLATFORM_XCB)
   #ifdef Success
   #undef Success
   #endif  // Success

   #ifdef Always
   #undef Always
   #endif  // Always

   #ifdef None
   #undef None
   #endif  // None
   #endif // defined(XR_USE_PLATFORM_XLIB) || defined(XR_USE_PLATFORM_XCB)

   #include <openxr/openxr.h>
   #include <openxr/openxr_platform.h>

   #include "input/XRInputHandler.h"
#endif

#include "parts/PartGroup.h"
#include <atomic>
#include <mutex>
#include "VRUIPanel.h"
#include "VRAutoResolution.h"
#include "VRViewMargin.h"

class MeshBuffer;

class VRDevice final
{
public:
   VRDevice(const Settings& settings);
   ~VRDevice();

   unsigned int GetEyeWidth() const { return m_eyeWidth; }
   unsigned int GetEyeHeight() const { return m_eyeHeight; }
   
   float GetLockbarWidth() const { return m_lockbarWidth; }
   void SetLockbarWidth(float width) { m_lockbarWidth = width; m_worldDirty = true; }
   float GetLockbarHeight() const { return m_lockbarHeight; }
   void SetLockbarHeight(float height) { m_lockbarHeight = height; m_worldDirty = true; }
   bool IsLockFeetToGround() const { return m_lockFeetToGround; }
   void SetLockFeetToGround(bool lock) { m_lockFeetToGround = lock; m_worldDirty = true; }

   void OffsetTable(float dx, float dy, float dz);
   void RecenterTable();
   float GetSceneOrientation() const { return m_orientation; }
   const Vertex3Ds& GetSceneOffset() const { return m_tablePos; }
   void SetSceneOrientation(float orientation) { m_orientation = orientation; m_worldDirty = true; }
   void SetSceneOffset(const Vertex3Ds& pos) { m_tablePos = pos; m_worldDirty = true; }
   float GetTablePitch() const { return m_tablePitch; }
   void SetTablePitch(float pitch) { m_tablePitch = pitch; m_worldDirty = true; }
   float GetTableYaw() const { return m_tableYaw; }
   void SetTableYaw(float yaw) { m_tableYaw = yaw; m_worldDirty = true; }
   void SaveVRSettings(Settings& settings) const;

   void UpdateVRPosition(PartGroupData::SpaceReference spaceRef, ModelViewProj& mvp);

   float GetPredictedDisplayTimestamp() const { return m_predictedDisplayTimestamp; }

private:
   unsigned int m_eyeWidth = 1080;
   unsigned int m_eyeHeight = 1020;

   float m_scale = 1.0f;
   float m_lockbarWidth = 57.0f; // Real world width of the lockbar in cm
   float m_lockbarHeight = 85.0f; // Real world height (from ground) of the lockbar in cm
   bool m_lockFeetToGround = true;
   float m_orientation = 0.0f;
   Vertex3Ds m_tablePos;
   float m_tablePitch = 0.0f; // Table tilt around the lockbar in degrees (does not apply to the room)
   float m_tableYaw = 0.0f; // Table rotation around its center in degrees
   float m_slope = 0.0f;

   float m_predictedDisplayTimestamp = 0.f;

   bool m_worldDirty = true;
   struct Viewpoint
   {
      Matrix3D m_toWorld; // Matrix to transform from this viewpoint to world coordinates
      Matrix3D m_view[2];
   };
   Viewpoint m_pfWorld;
   Viewpoint m_cabWorld;
   Viewpoint m_feetWorld;
   Viewpoint m_roomWorld;
   Matrix3D m_roomProj[2];
   Matrix3D m_sceneProj[2];

#ifdef ENABLE_XR
public:
   int GetDisplayRefreshRateMode() const { return m_displayRefreshRateMode; }
   void SetDisplayRefreshRateMode(int mode);
   // Mixed reality (Meta Quest passthrough behind the rendered scene, the scene background being transparent)
   bool IsPassthroughSupported() const { return m_passthroughAvailable; }
   bool IsPassthroughEnabled() const { return m_passthroughEnabled; }
   bool SetPassthroughEnabled(bool enable); // Returns false if passthrough is not available. Applied by the render thread
   bool IsOpenXRReady() const { return m_xrInstance != XR_NULL_HANDLE; }
   void SetupHMD();
   bool IsOpenXRHMDReady() const { return m_systemID != XR_NULL_SYSTEM_ID; }
   void CreateSession();
   void ReleaseSession();
   void* GetGraphicContext() const;
   bgfx::RendererType::Enum GetGraphicContextType() const;
   void PollEvents();
   void RenderFrame(class RenderDevice* rd, const std::function<void(RenderTarget* vrRenderTarget)>& submitFrame);
   void UpdateVisibilityMask(class RenderDevice* rd);
   bool UseDepthBuffer() const { return m_depthExtensionSupported; }
   bgfx::TextureFormat::Enum GetDepthFormat() const { return m_depthSwapchainInfo.format; }

   void DiscardVisibilityMask() { m_visibilityMask = nullptr; }
   std::shared_ptr<MeshBuffer> GetVisibilityMask() const { return m_visibilityMask; }

   Matrix3D* GetVisibilityMaskProjs() { return &m_visibilityMaskProj[0]; }

   // Automatic resolution, adjusted while playing: returns the scale to start with, or the one selected by the user if disabled
   float StartAutoResolution(const Settings& tableSettings);
   bool IsAutoResolutionEnabled() const { return m_autoResolutionEnabled; }
   enum SwitchMode { SwitchOff, SwitchOn, SwitchCompare };
   int GetSimplifiedPartsMode() const { return m_simplifiedPartsMode; }
   void SetSimplifiedPartsMode(const int mode) { m_simplifiedPartsMode = mode; } // Applied immediately, if not disabled when the table was loaded
   int GetHalfReflectionsMode() const { return m_halfReflectionsMode; }
   void SetHalfReflectionsMode(const int mode) { m_halfReflectionsMode = mode; } // Applied immediately
   int GetFastShadingMode() const { return m_fastShadingMode; }
   void SetFastShadingMode(const int mode) { m_fastShadingMode = mode; } // Applied immediately
   void SetAutoResolutionEnabled(const bool enabled) { m_autoResolutionEnabled = enabled; } // Applied immediately, the current resolution being kept when disabled
   float GetAutoResolutionScale() const { return m_autoResolution.GetScale(); }

   // Get the per eye transforms from UI pixels to clip space, returns false if the headset was not located yet
   bool GetUIMatrices(const bool interactive, const float uiWidth, const float uiHeight, Matrix3D uiToClip[2]);

   void EnableControllerViewCentering(bool enable) { m_controllerViewCentering = enable; }
   bool IsControllerViewCenteringEnabled() const { return m_controllerViewCentering; }

   // Guided placement of the table on an arcade controller which has holders for the VR controllers (see ArcadeControllerPage)
   struct ControllerPose
   {
      bool tracked = false; // Seen by the headset (or by its own sensors), so the position can be trusted
      Vertex3Ds position; // Tracking space, in meters
   };
   void EnableControllerTracking(const bool enable) { m_trackControllers = enable; }
   void GetControllerPoses(ControllerPose& left, ControllerPose& right) const;
   bool AreControllersSwapped() const { return m_controllersSwapped; } // Left one on the right, as seen by the player
   // Place the table once, from the positions of the controllers in their holders. Not persisted until SaveArcadePlacement
   void PlaceTableFromControllers(const Vertex3Ds& leftPos, const Vertex3Ds& rightPos);
   void SaveArcadePlacement();

   // View adjust modes: while enabled, the controller sticks adjust the view instead of being sent to the game
   enum class ViewAdjustMode : uint8_t
   {
      None,
      SizeDistance, // Left stick Y: table distance, right stick Y: table size
      PositionAngle // Left stick: table left/right & up/down, right stick: table horizontal & vertical angle
   };
   // Enable the given mode, or disable it if it is already enabled. Returns the new mode.
   ViewAdjustMode ToggleViewAdjustMode(ViewAdjustMode mode);
   ViewAdjustMode GetViewAdjustMode() const { return m_viewAdjustMode; }
   bool IsViewAdjustMode() const { return m_viewAdjustMode != ViewAdjustMode::None; }
   // Leave any view adjust mode and restore the default table position, orientation, angles and size (persisted for all tables)
   void ResetView();

   enum class SwapchainType : uint8_t
   {
      COLOR,
      DEPTH
   };

   struct SwapchainInfo
   {
      XrSwapchain swapchain = XR_NULL_HANDLE;
      uint32_t width = 0;
      uint32_t height = 0;
      uint32_t arraySize = 0;
      bool isDepth = false;
      int64_t backendFormat = 0;
      bgfx::TextureFormat::Enum format;
      std::vector<bgfx::TextureHandle> imageViews;
   };

private:
   XrInstance m_xrInstance = XR_NULL_HANDLE;
   std::vector<const char*> m_activeAPILayers;
   std::vector<const char*> m_activeInstanceExtensions;
   std::vector<std::string> m_apiLayers;

   XrFormFactor m_formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
   XrSystemId m_systemID = {};
   XrSystemProperties m_systemProperties = { XR_TYPE_SYSTEM_PROPERTIES };

   XrSession m_session = {};
   XrSessionState m_sessionState = XR_SESSION_STATE_UNKNOWN;
   bool m_applicationRunning = true;
   bool m_sessionRunning = false;

   std::vector<XrViewConfigurationType> m_applicationViewConfigurations = { XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_MONO };
   std::vector<XrViewConfigurationType> m_viewConfigurations;
   XrViewConfigurationType m_viewConfiguration = XR_VIEW_CONFIGURATION_TYPE_MAX_ENUM;
   std::vector<XrViewConfigurationView> m_viewConfigurationViews;

   SwapchainInfo m_colorSwapchainInfo = {};
   SwapchainInfo m_depthSwapchainInfo = {};
   std::vector<std::unique_ptr<RenderTarget>> m_swapchainRenderTargets;
   std::vector<XrEnvironmentBlendMode> m_applicationEnvironmentBlendModes = { XR_ENVIRONMENT_BLEND_MODE_OPAQUE, XR_ENVIRONMENT_BLEND_MODE_ADDITIVE };
   std::vector<XrEnvironmentBlendMode> m_environmentBlendModes = {};
   XrEnvironmentBlendMode m_environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_MAX_ENUM;

   XrSpace m_referenceSpace = XR_NULL_HANDLE;
   
   bool m_headsetViewCentering = false;
   bool m_controllerViewCentering = false;
   std::atomic<bool> m_trackControllers = false;
   mutable std::mutex m_controllerPoseMutex;
   ControllerPose m_controllerPoses[2]; // left, right
   std::atomic<bool> m_controllersSwapped = false;
   bool m_lockbarSetByControllers = false; // Lockbar size/height were overriden by controller view centering (restored from settings on recentering)
   ViewAdjustMode m_viewAdjustMode = ViewAdjustMode::None;
   XrSpace m_leftControllerSpace = XR_NULL_HANDLE;
   XrSpace m_rightControllerSpace = XR_NULL_HANDLE;

   struct RenderLayerInfo
   {
      XrTime predictedDisplayTime = 0;
      std::vector<XrCompositionLayerBaseHeader*> layers;
      XrCompositionLayerProjection layerProjection = { XR_TYPE_COMPOSITION_LAYER_PROJECTION };
      std::vector<XrCompositionLayerProjectionView> layerProjectionViews;
      std::vector<XrCompositionLayerDepthInfoKHR> depthInfoViews;
      XrCompositionLayerPassthroughFB layerPassthrough = { XR_TYPE_COMPOSITION_LAYER_PASSTHROUGH_FB };
   };

   bool m_depthExtensionSupported = false;
   bool m_colorSpaceExtensionSupported = false;
   #if BX_PLATFORM_WINDOWS
   bool m_win32PerfCounterExtensionSupported = false;
   PFN_xrConvertTimeToWin32PerformanceCounterKHR m_xrConvertTimeToWin32PerformanceCounterKHR = nullptr;
   #elif BX_PLATFORM_ANDROID
   bool m_convertTimespecTimeExtensionSupported = false;
   PFN_xrConvertTimeToTimespecTimeKHR m_xrConvertTimeToTimespecTimeKHR = nullptr;
   #endif
   bool m_displayRefreshRateExtensionSupported = false;
   PFN_xrGetDisplayRefreshRateFB m_xrGetDisplayRefreshRateFB = nullptr;
   PFN_xrRequestDisplayRefreshRateFB m_xrRequestDisplayRefreshRateFB = nullptr;
   int m_displayRefreshRateMode = 0;
   void ApplyDisplayRefreshRate();
   void LogDisplayRefreshRates() const;

   Matrix3D m_nextProj[2];
   Matrix3D m_visibilityMaskProj[2]; // Without the view margin, so that the hidden area is moved to the border of the enlarged image
   VRViewMargin m_viewMargin;
   int64_t m_viewMarginLastFrame = 0;
   void UpdateViewMargin(const XrFrameState& frameState, vector<XrView>& views); // Render thread

   // Written by the render thread before requesting a frame to the logic thread, like the view matrices above
   VRUIPanel::HeadState m_uiHead;
   bool m_uiHeadValid = false;
   VRUIPanel m_uiPanel;

   std::mutex m_autoResolutionMutex; // Started by the logic thread, then used by the render thread
   VRAutoResolution m_autoResolution;
   std::atomic<bool> m_autoResolutionEnabled = false;
   std::atomic<int> m_fastShadingMode = 0;
   std::atomic<int> m_halfReflectionsMode = 0;
   std::atomic<int> m_simplifiedPartsMode = 0;
   void UpdateLiveSwitches(const float elapsed, const float gpuMs, const bool isPlaying); // Render thread
   struct
   {
      std::atomic<bool>* flag = nullptr; // Compared option
      float time = 0.f; // Time since last switch, in seconds
      double gpuMs[2] = { 0., 0. }; // Sum of measured GPU time, when off/on
      int count[2] = { 0, 0 };
      int nSwitches = 0;
   } m_comparison;
   void UpdateAutoResolution(const XrFrameState& frameState, const bool isPlaying); // Render thread
   void RequestRefreshRate(const float rate);
   static constexpr int AutoRefreshRateMode = 5;
   std::atomic<bool> m_displayRefreshRateDirty = false;
   float m_autoResolutionLogTime = 0.f;
   int m_performanceLogCount = 0;
   int64_t m_autoResolutionLastFrame = 0;

   // Timings measured by the headset
   bool m_performanceMetricsExtensionSupported = false;
   PFN_xrQueryPerformanceMetricsCounterMETA m_xrQueryPerformanceMetricsCounterMETA = nullptr;
   XrPath m_gpuTimePath = XR_NULL_PATH;
   XrPath m_cpuTimePath = XR_NULL_PATH;
   void EnablePerformanceMetrics();
   float QueryPerformanceMetric(const XrPath path) const; // 0 if not available

   bool m_debugUtilsExtensionSupported = false;
   XrDebugUtilsMessengerEXT m_debugUtilsMessenger = XR_NULL_HANDLE;
   static XrBool32 OpenXRMessageCallbackFunction(XrDebugUtilsMessageSeverityFlagsEXT messageSeverity, XrDebugUtilsMessageTypeFlagsEXT messageType, const XrDebugUtilsMessengerCallbackDataEXT* pCallbackData, void* pUserData);

   bool m_visibilityMaskExtensionSupported = false;
   PFN_xrGetVisibilityMaskKHR xrGetVisibilityMaskKHR = nullptr;
   bool m_visibilityMaskDirty = true;
   std::shared_ptr<MeshBuffer> m_visibilityMask;

   bool m_passthroughExtensionSupported = false;
   XrPassthroughFB m_passthrough = XR_NULL_HANDLE;
   XrPassthroughLayerFB m_passthroughLayer = XR_NULL_HANDLE;
   bool m_passthroughAvailable = false;
   std::atomic<bool> m_passthroughEnabled = false; // Requested state
   uint32_t m_passthroughShutdownTime = 0;
   void UpdatePassthrough();
   void DestroyPassthroughLayer();
   void DestroyPassthrough();

   bool m_performanceSettingsExtensionSupported = false;
   uint32_t m_performanceRequestTime = 0;
   int m_nPerformanceRequests = 0;
   void RequestPerformanceLevels();

   bgfx::RendererType::Enum m_rendererType;
   std::unique_ptr<class XRGraphicBackend> m_backend;

   float m_sceneSize = 0.f;

   XRInputHandler* m_xrInputHandler = nullptr;
#endif
};
