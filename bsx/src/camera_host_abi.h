/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
/* Internal BSX-plugin-only bridge between BSX.asi (CameraManager) and BSX.Lua.dll.
 * Hidden from bsx_get_service() and reserved in register_service().
 * Keeps BSX.Lua's Free Cam flight, bookmark aim restore, ambient FOV/roll, and DOF
 * sharing the exact same native hooks and lease arbitration as BSX.Camera/1. */
#ifndef BSX_CAMERA_HOST_ABI_H
#define BSX_CAMERA_HOST_ABI_H
#include <bsx/camera.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BSX_CAMERA_HOST_SERVICE_V1 "BSX.Camera.Host/1"
#define BSX_CAMERA_HOST_VERSION 1u

typedef struct bsx_camera_dof_v1 {
    uint32_t struct_size;
    uint8_t override_active;
    uint8_t enabled;
    uint8_t live_valid;
    uint8_t live_enabled;
    float focus_distance;
    float focal_length;
    float aperture;
    float bokeh_size;
    float live_focus_distance;
    float live_focal_length;
    float live_aperture;
    float live_bokeh_size;
} bsx_camera_dof_v1;

typedef struct bsx_camera_host_service_v1 {
    uint32_t struct_size;
    uint32_t api_version; /* BSX_CAMERA_HOST_VERSION */
    void* context;

    /* Lazily arm camera hooks (WriteCameraPose, ComposeCamera, FOV, transform, input). */
    bsx_result (*ensure_hooks)(void* context, uint8_t full_mutators,
                               char* err_out, size_t err_cap);

    /* Free Cam flight speed (1.0..200.0) and position/aim restore on an active Free Cam lease. */
    bsx_result (*set_free_cam_speed)(void* context, bsx_camera_lease lease, float speed,
                                     char* err_out, size_t err_cap);
    float (*get_free_cam_speed)(void* context);
    bsx_result (*set_free_cam_pos)(void* context, bsx_camera_lease lease,
                                   float x, float y, float z,
                                   uint8_t has_direction,
                                   float fwd_x, float fwd_y, float fwd_z,
                                   char* err_out, size_t err_cap);

    /* Ambient Lua FOV and roll (allowed when no external plugin owns the camera lease). */
    bsx_result (*set_ambient_fov)(void* context, bsx_plugin* requester,
                                  uint8_t active, float fov_deg,
                                  char* err_out, size_t err_cap);
    uint8_t (*get_ambient_fov)(void* context, float* out_deg);
    bsx_result (*set_ambient_roll)(void* context, bsx_plugin* requester,
                                   float roll_deg,
                                   char* err_out, size_t err_cap);
    float (*get_ambient_roll)(void* context);

    /* Depth of Field override and live observation on ComposeCamera. */
    bsx_result (*set_dof)(void* context, bsx_plugin* requester,
                          uint8_t override_active, uint8_t enabled,
                          float focus_distance, float focal_length,
                          float aperture, float bokeh_size,
                          char* err_out, size_t err_cap);
    uint8_t (*get_dof)(void* context, bsx_camera_dof_v1* out);

    /* Clears Lua-owned ambient FOV, roll, DOF, and resets any lease held by requester. */
    void (*reset_lua_state)(void* context, bsx_plugin* requester);

    /* Reset cached pose/projection observer state on world leave. */
    void (*reset_observer)(void* context);
} bsx_camera_host_service_v1;

#ifdef __cplusplus
}
#endif
#endif /* BSX_CAMERA_HOST_ABI_H */
