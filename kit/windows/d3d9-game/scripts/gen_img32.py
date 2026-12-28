#!/usr/bin/env python3
"""gen_img32.py - emit src/gen/w32_img.c for one or more PE images (exe + lifted DLLs).

Per image: section layout, imports (bound at load time by name/ordinal), exports, lifted-function table, TLS
callbacks, entry. Nothing here may contain a runtime decision; it is pure data plus thin per-image wrappers.

Usage: gen_img32.py --image exe=<path> [--image crt=<path> --load-base crt=0x30000000] --out src/gen/w32_img.c
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lift_pe import PE

try:
    import w32_shims
except ImportError:
    w32_shims = None


# extra (non-import) guest stubs: COM method thunks used by the D3D9/DirectInput shims. Order defines the slot index.
# Every stdcall arity below counts ALL arguments including `this` (the guest return slot is popped by the thunk too).
EXTRA = [
    ("d9_QueryInterface", 3), ("d9_AddRef", 1), ("d9_Release", 1),
    # IDirect3D9
    ("d9_RegisterSoftwareDevice", 2), ("d9_GetAdapterCount", 1), ("d9_GetAdapterIdentifier", 4),
    ("d9_GetAdapterModeCount", 3), ("d9_EnumAdapterModes", 5), ("d9_GetAdapterDisplayMode", 3),
    ("d9_CheckDeviceType", 6), ("d9_CheckDeviceFormat", 7), ("d9_CheckDeviceMultiSampleType", 7),
    ("d9_CheckDepthStencilMatch", 6), ("d9_CheckDeviceFormatConversion", 5), ("d9_GetDeviceCaps", 4),
    ("d9_GetAdapterMonitor", 2), ("d9_CreateDevice", 7),
    # shared D3D resource base
    ("d9_res_GetDevice", 2), ("d9_res_GetType", 1), ("d9_res_GetLevelCount", 1),
    # IDirect3DDevice9
    ("d9d_TestCooperativeLevel", 1), ("d9d_GetAvailableTextureMem", 1), ("d9d_EvictManagedResources", 1),
    ("d9d_GetDirect3D", 2), ("d9d_GetDeviceCaps", 2), ("d9d_GetDisplayMode", 3),
    ("d9d_GetCreationParameters", 2), ("d9d_SetCursorProperties", 4), ("d9d_SetCursorPosition", 3),
    ("d9d_ShowCursor", 2), ("d9d_CreateAdditionalSwapChain", 3), ("d9d_GetSwapChain", 3),
    ("d9d_GetNumberOfSwapChains", 1), ("d9d_Reset", 2), ("d9d_Present", 5), ("d9d_GetBackBuffer", 5),
    ("d9d_GetRasterStatus", 3), ("d9d_SetDialogBoxMode", 2), ("d9d_SetGammaRamp", 4), ("d9d_GetGammaRamp", 3),
    ("d9d_CreateTexture", 9), ("d9d_CreateVolumeTexture", 10), ("d9d_CreateCubeTexture", 8),
    ("d9d_CreateVertexBuffer", 7), ("d9d_CreateIndexBuffer", 7), ("d9d_CreateRenderTarget", 9),
    ("d9d_CreateDepthStencilSurface", 9), ("d9d_UpdateSurface", 5), ("d9d_UpdateTexture", 3),
    ("d9d_GetRenderTargetData", 3), ("d9d_GetFrontBufferData", 3), ("d9d_StretchRect", 6),
    ("d9d_ColorFill", 4), ("d9d_CreateOffscreenPlainSurface", 7), ("d9d_SetRenderTarget", 3),
    ("d9d_GetRenderTarget", 3), ("d9d_SetDepthStencilSurface", 2), ("d9d_GetDepthStencilSurface", 2),
    ("d9d_BeginScene", 1), ("d9d_EndScene", 1), ("d9d_Clear", 7), ("d9d_SetTransform", 3),
    ("d9d_GetTransform", 3), ("d9d_MultiplyTransform", 3), ("d9d_SetViewport", 2), ("d9d_GetViewport", 2),
    ("d9d_SetMaterial", 2), ("d9d_GetMaterial", 2), ("d9d_SetLight", 3), ("d9d_GetLight", 3),
    ("d9d_LightEnable", 3), ("d9d_GetLightEnable", 3), ("d9d_SetClipPlane", 3), ("d9d_GetClipPlane", 3),
    ("d9d_SetRenderState", 3), ("d9d_GetRenderState", 3), ("d9d_CreateStateBlock", 3),
    ("d9d_BeginStateBlock", 1), ("d9d_EndStateBlock", 2), ("d9d_SetClipStatus", 2), ("d9d_GetClipStatus", 2),
    ("d9d_StateBlock_Capture", 1), ("d9d_StateBlock_Apply", 1),
    ("d9d_GetTexture", 3), ("d9d_SetTexture", 3), ("d9d_GetTextureStageState", 4),
    ("d9d_SetTextureStageState", 4), ("d9d_GetSamplerState", 4), ("d9d_SetSamplerState", 4),
    ("d9d_ValidateDevice", 2), ("d9d_SetPaletteEntries", 3), ("d9d_GetPaletteEntries", 3),
    ("d9d_SetCurrentTexturePalette", 2), ("d9d_GetCurrentTexturePalette", 2), ("d9d_SetScissorRect", 2),
    ("d9d_GetScissorRect", 2), ("d9d_SetSoftwareVertexProcessing", 2), ("d9d_GetSoftwareVertexProcessing", 1),
    ("d9d_SetNPatchMode", 2), ("d9d_GetNPatchMode", 1), ("d9d_DrawPrimitive", 4),
    ("d9d_DrawIndexedPrimitive", 7), ("d9d_DrawPrimitiveUP", 5), ("d9d_DrawIndexedPrimitiveUP", 9),
    ("d9d_ProcessVertices", 7), ("d9d_CreateVertexDeclaration", 3), ("d9d_SetVertexDeclaration", 2),
    ("d9d_GetVertexDeclaration", 2), ("d9d_SetFVF", 2), ("d9d_GetFVF", 2),
    ("d9d_CreateVertexShader", 3), ("d9d_SetVertexShader", 2), ("d9d_GetVertexShader", 2),
    ("d9d_SetVertexShaderConstantF", 4), ("d9d_GetVertexShaderConstantF", 4),
    ("d9d_SetVertexShaderConstantI", 4), ("d9d_GetVertexShaderConstantI", 4),
    ("d9d_SetVertexShaderConstantB", 4), ("d9d_GetVertexShaderConstantB", 4),
    ("d9d_SetStreamSource", 5), ("d9d_GetStreamSource", 5), ("d9d_SetStreamSourceFreq", 3),
    ("d9d_GetStreamSourceFreq", 3), ("d9d_SetIndices", 2), ("d9d_GetIndices", 2),
    ("d9d_CreatePixelShader", 3), ("d9d_SetPixelShader", 2), ("d9d_GetPixelShader", 2),
    ("d9d_SetPixelShaderConstantF", 4), ("d9d_GetPixelShaderConstantF", 4),
    ("d9d_SetPixelShaderConstantI", 4), ("d9d_GetPixelShaderConstantI", 4),
    ("d9d_SetPixelShaderConstantB", 4), ("d9d_GetPixelShaderConstantB", 4),
    ("d9d_DrawRectPatch", 4), ("d9d_DrawTriPatch", 4), ("d9d_DeletePatch", 2), ("d9d_CreateQuery", 3),
    # IDirect3DTexture9 / Cube / Volume
    ("d9_tex_GetLevelDesc", 3), ("d9_tex_GetSurfaceLevel", 3), ("d9_tex_LockRect", 5),
    ("d9_tex_UnlockRect", 2), ("d9_tex_AddDirtyRect", 2), ("d9_tex_GetCubeMapSurface", 4),
    ("d9_tex_LockRectCube", 6), ("d9_tex_UnlockRectCube", 3), ("d9_tex_AddDirtyRectCube", 3),
    ("d9_tex_GetVolumeLevel", 3), ("d9_tex_LockBox", 5), ("d9_tex_UnlockBox", 2), ("d9_tex_AddDirtyBox", 2),
    # IDirect3DSurface9 / VertexBuffer9 / IndexBuffer9 / Shader9 / Query9
    ("d9_surf_GetContainer", 3), ("d9_surf_GetDesc", 2), ("d9_surf_LockRect", 4), ("d9_surf_UnlockRect", 1),
    ("d9_buf_Lock", 5), ("d9_buf_Unlock", 1), ("d9_buf_GetDesc", 2), ("d9_shd_GetFunction", 3),
    ("d9_query_GetDevice", 2), ("d9_query_GetType", 1), ("d9_query_GetDataSize", 1),
    ("d9_query_Issue", 2), ("d9_query_GetData", 4), ("d9_decl_GetDeclaration", 3),
    # DirectInput8 A/W COM interfaces (names start dim_/did_ so the generated macro names stay unique)
    ("dim_CreateDevice", 4), ("dim_EnumDevices", 5), ("dim_GetDeviceStatus", 2),
    ("dim_RunControlPanel", 3), ("dim_Initialize", 3), ("dim_FindDevice", 4),
    ("did_GetCapabilities", 2), ("did_EnumObjects", 4), ("did_GetProperty", 3),
    ("did_SetProperty", 3), ("did_Acquire", 1), ("did_Unacquire", 1),
    ("did_GetDeviceState", 3), ("did_GetDeviceData", 5), ("did_SetDataFormat", 2),
    ("did_SetEventNotification", 2), ("did_SetCooperativeLevel", 3),
    ("did_GetObjectInfo", 4), ("did_GetDeviceInfo", 2), ("did2_RunControlPanel", 3),
    ("did2_Initialize", 4), ("did_CreateEffect", 5), ("did_EnumEffects", 4),
    ("did_GetEffectInfo", 3), ("did_GetForceFeedbackState", 2),
    ("did_SendForceFeedbackCommand", 2), ("did_EnumCreatedEffectObjects", 4),
    ("did_Escape", 2), ("did_Poll", 1), ("did_SendDeviceData", 5),
    ("did_EnumEffectsInFile", 5), ("did_WriteEffectToFile", 5),
    ("did_BuildActionMap", 4), ("did_SetActionMap", 4), ("did_GetImageInfo", 2),
    # DirectSound 8 COM interfaces (Hamsterball sound effects); arities include `this`
    ("sndd_QueryInterface", 3), ("sndd_AddRef", 1), ("sndd_Release", 1),
    ("sndd_CreateSoundBuffer", 4), ("sndd_GetCaps", 2), ("sndd_DuplicateSoundBuffer", 3),
    ("sndd_SetCooperativeLevel", 3), ("sndd_Compact", 1), ("sndd_GetSpeakerConfig", 2),
    ("sndd_SetSpeakerConfig", 2), ("sndd_Initialize", 2),
    ("sndb_QueryInterface", 3), ("sndb_AddRef", 1), ("sndb_Release", 1), ("sndb_GetCaps", 2),
    ("sndb_GetCurrentPosition", 3), ("sndb_GetFormat", 4), ("sndb_GetVolume", 2), ("sndb_GetPan", 2),
    ("sndb_GetFrequency", 2), ("sndb_GetStatus", 2), ("sndb_Initialize", 3), ("sndb_Lock", 8),
    ("sndb_Play", 4), ("sndb_SetCurrentPosition", 2), ("sndb_SetFormat", 2), ("sndb_SetVolume", 2),
    ("sndb_SetPan", 2), ("sndb_SetFrequency", 2), ("sndb_Stop", 1), ("sndb_Unlock", 5), ("sndb_Restore", 1),
    # Direct3D 8 COM interfaces (Hamsterball): arities include `this`
    ("d8_d3d_QueryInterface", 3),
    ("d8_d3d_AddRef", 1),
    ("d8_d3d_Release", 1),
    ("d8_d3d_RegisterSoftwareDevice", 2),
    ("d8_d3d_GetAdapterCount", 1),
    ("d8_d3d_GetAdapterIdentifier", 4),
    ("d8_d3d_GetAdapterModeCount", 2),
    ("d8_d3d_EnumAdapterModes", 4),
    ("d8_d3d_GetAdapterDisplayMode", 3),
    ("d8_d3d_CheckDeviceType", 6),
    ("d8_d3d_CheckDeviceFormat", 7),
    ("d8_d3d_CheckDeviceMultiSampleType", 6),
    ("d8_d3d_CheckDepthStencilMatch", 6),
    ("d8_d3d_GetDeviceCaps", 4),
    ("d8_d3d_GetAdapterMonitor", 2),
    ("d8_d3d_CreateDevice", 7),
    ("d8_dev_QueryInterface", 3),
    ("d8_dev_AddRef", 1),
    ("d8_dev_Release", 1),
    ("d8_dev_TestCooperativeLevel", 1),
    ("d8_dev_GetAvailableTextureMem", 1),
    ("d8_dev_ResourceManagerDiscardBytes", 2),
    ("d8_dev_GetDirect3D", 2),
    ("d8_dev_GetDeviceCaps", 2),
    ("d8_dev_GetDisplayMode", 2),
    ("d8_dev_GetCreationParameters", 2),
    ("d8_dev_SetCursorProperties", 4),
    ("d8_dev_SetCursorPosition", 4),
    ("d8_dev_ShowCursor", 2),
    ("d8_dev_CreateAdditionalSwapChain", 3),
    ("d8_dev_Reset", 2),
    ("d8_dev_Present", 5),
    ("d8_dev_GetBackBuffer", 4),
    ("d8_dev_GetRasterStatus", 2),
    ("d8_dev_SetGammaRamp", 3),
    ("d8_dev_GetGammaRamp", 2),
    ("d8_dev_CreateTexture", 8),
    ("d8_dev_CreateVolumeTexture", 9),
    ("d8_dev_CreateCubeTexture", 7),
    ("d8_dev_CreateVertexBuffer", 6),
    ("d8_dev_CreateIndexBuffer", 6),
    ("d8_dev_CreateRenderTarget", 7),
    ("d8_dev_CreateDepthStencilSurface", 6),
    ("d8_dev_CreateImageSurface", 5),
    ("d8_dev_CopyRects", 6),
    ("d8_dev_UpdateTexture", 3),
    ("d8_dev_GetFrontBuffer", 2),
    ("d8_dev_SetRenderTarget", 3),
    ("d8_dev_GetRenderTarget", 2),
    ("d8_dev_GetDepthStencilSurface", 2),
    ("d8_dev_BeginScene", 1),
    ("d8_dev_EndScene", 1),
    ("d8_dev_Clear", 7),
    ("d8_dev_SetTransform", 3),
    ("d8_dev_GetTransform", 3),
    ("d8_dev_MultiplyTransform", 3),
    ("d8_dev_SetViewport", 2),
    ("d8_dev_GetViewport", 2),
    ("d8_dev_SetMaterial", 2),
    ("d8_dev_GetMaterial", 2),
    ("d8_dev_SetLight", 3),
    ("d8_dev_GetLight", 3),
    ("d8_dev_LightEnable", 3),
    ("d8_dev_GetLightEnable", 3),
    ("d8_dev_SetClipPlane", 3),
    ("d8_dev_GetClipPlane", 3),
    ("d8_dev_SetRenderState", 3),
    ("d8_dev_GetRenderState", 3),
    ("d8_dev_BeginStateBlock", 1),
    ("d8_dev_EndStateBlock", 2),
    ("d8_dev_ApplyStateBlock", 2),
    ("d8_dev_CaptureStateBlock", 2),
    ("d8_dev_DeleteStateBlock", 2),
    ("d8_dev_CreateStateBlock", 3),
    ("d8_dev_SetClipStatus", 2),
    ("d8_dev_GetClipStatus", 2),
    ("d8_dev_GetTexture", 3),
    ("d8_dev_SetTexture", 3),
    ("d8_dev_GetTextureStageState", 4),
    ("d8_dev_SetTextureStageState", 4),
    ("d8_dev_ValidateDevice", 2),
    ("d8_dev_GetInfo", 4),
    ("d8_dev_SetPaletteEntries", 3),
    ("d8_dev_GetPaletteEntries", 3),
    ("d8_dev_SetCurrentTexturePalette", 2),
    ("d8_dev_GetCurrentTexturePalette", 2),
    ("d8_dev_DrawPrimitive", 4),
    ("d8_dev_DrawIndexedPrimitive", 6),
    ("d8_dev_DrawPrimitiveUP", 5),
    ("d8_dev_DrawIndexedPrimitiveUP", 9),
    ("d8_dev_ProcessVertices", 6),
    ("d8_dev_CreateVertexShader", 5),
    ("d8_dev_SetVertexShader", 2),
    ("d8_dev_GetVertexShader", 2),
    ("d8_dev_DeleteVertexShader", 2),
    ("d8_dev_SetVertexShaderConstant", 4),
    ("d8_dev_GetVertexShaderConstant", 4),
    ("d8_dev_GetVertexShaderDeclaration", 4),
    ("d8_dev_GetVertexShaderFunction", 4),
    ("d8_dev_SetStreamSource", 4),
    ("d8_dev_GetStreamSource", 4),
    ("d8_dev_SetIndices", 3),
    ("d8_dev_GetIndices", 3),
    ("d8_dev_CreatePixelShader", 3),
    ("d8_dev_SetPixelShader", 2),
    ("d8_dev_GetPixelShader", 2),
    ("d8_dev_DeletePixelShader", 2),
    ("d8_dev_SetPixelShaderConstant", 4),
    ("d8_dev_GetPixelShaderConstant", 4),
    ("d8_dev_GetPixelShaderFunction", 4),
    ("d8_dev_DrawRectPatch", 4),
    ("d8_dev_DrawTriPatch", 4),
    ("d8_dev_DeletePatch", 2),
    ("d8_tex_QueryInterface", 3),
    ("d8_tex_AddRef", 1),
    ("d8_tex_Release", 1),
    ("d8_tex_GetDevice", 2),
    ("d8_tex_SetPrivateData", 5),
    ("d8_tex_GetPrivateData", 4),
    ("d8_tex_FreePrivateData", 2),
    ("d8_tex_SetPriority", 2),
    ("d8_tex_GetPriority", 1),
    ("d8_tex_PreLoad", 1),
    ("d8_tex_GetType", 1),
    ("d8_tex_SetLOD", 2),
    ("d8_tex_GetLOD", 1),
    ("d8_tex_GetLevelCount", 1),
    ("d8_tex_GetLevelDesc", 3),
    ("d8_tex_GetSurfaceLevel", 3),
    ("d8_tex_LockRect", 5),
    ("d8_tex_UnlockRect", 2),
    ("d8_tex_AddDirtyRect", 2),
    ("d8_cube_QueryInterface", 3),
    ("d8_cube_AddRef", 1),
    ("d8_cube_Release", 1),
    ("d8_cube_GetDevice", 2),
    ("d8_cube_SetPrivateData", 5),
    ("d8_cube_GetPrivateData", 4),
    ("d8_cube_FreePrivateData", 2),
    ("d8_cube_SetPriority", 2),
    ("d8_cube_GetPriority", 1),
    ("d8_cube_PreLoad", 1),
    ("d8_cube_GetType", 1),
    ("d8_cube_SetLOD", 2),
    ("d8_cube_GetLOD", 1),
    ("d8_cube_GetLevelCount", 1),
    ("d8_cube_GetLevelDesc", 3),
    ("d8_cube_GetCubeMapSurface", 4),
    ("d8_cube_LockRect", 6),
    ("d8_cube_UnlockRect", 3),
    ("d8_cube_AddDirtyRect", 3),
    ("d8_vtex_QueryInterface", 3),
    ("d8_vtex_AddRef", 1),
    ("d8_vtex_Release", 1),
    ("d8_vtex_GetDevice", 2),
    ("d8_vtex_SetPrivateData", 5),
    ("d8_vtex_GetPrivateData", 4),
    ("d8_vtex_FreePrivateData", 2),
    ("d8_vtex_SetPriority", 2),
    ("d8_vtex_GetPriority", 1),
    ("d8_vtex_PreLoad", 1),
    ("d8_vtex_GetType", 1),
    ("d8_vtex_SetLOD", 2),
    ("d8_vtex_GetLOD", 1),
    ("d8_vtex_GetLevelCount", 1),
    ("d8_vtex_GetLevelDesc", 3),
    ("d8_vtex_GetVolumeLevel", 3),
    ("d8_vtex_LockBox", 5),
    ("d8_vtex_UnlockBox", 2),
    ("d8_vtex_AddDirtyBox", 2),
    ("d8_surf_QueryInterface", 3),
    ("d8_surf_AddRef", 1),
    ("d8_surf_Release", 1),
    ("d8_surf_GetDevice", 2),
    ("d8_surf_SetPrivateData", 5),
    ("d8_surf_GetPrivateData", 4),
    ("d8_surf_FreePrivateData", 2),
    ("d8_surf_GetContainer", 3),
    ("d8_surf_GetDesc", 2),
    ("d8_surf_LockRect", 4),
    ("d8_surf_UnlockRect", 1),
    ("d8_vb_QueryInterface", 3),
    ("d8_vb_AddRef", 1),
    ("d8_vb_Release", 1),
    ("d8_vb_GetDevice", 2),
    ("d8_vb_SetPrivateData", 5),
    ("d8_vb_GetPrivateData", 4),
    ("d8_vb_FreePrivateData", 2),
    ("d8_vb_SetPriority", 2),
    ("d8_vb_GetPriority", 1),
    ("d8_vb_PreLoad", 1),
    ("d8_vb_GetType", 1),
    ("d8_vb_Lock", 5),
    ("d8_vb_Unlock", 1),
    ("d8_vb_GetDesc", 2),
    ("d8_ib_QueryInterface", 3),
    ("d8_ib_AddRef", 1),
    ("d8_ib_Release", 1),
    ("d8_ib_GetDevice", 2),
    ("d8_ib_SetPrivateData", 5),
    ("d8_ib_GetPrivateData", 4),
    ("d8_ib_FreePrivateData", 2),
    ("d8_ib_SetPriority", 2),
    ("d8_ib_GetPriority", 1),
    ("d8_ib_PreLoad", 1),
    ("d8_ib_GetType", 1),
    ("d8_ib_Lock", 5),
    ("d8_ib_Unlock", 1),
    ("d8_ib_GetDesc", 2),
    ("d8_swap_QueryInterface", 3),
    ("d8_swap_AddRef", 1),
    ("d8_swap_Release", 1),
    ("d8_swap_Present", 5),
    ("d8_swap_GetBackBuffer", 4),
    ("d8_vol_QueryInterface", 3),
    ("d8_vol_AddRef", 1),
    ("d8_vol_Release", 1),
    ("d8_vol_GetDevice", 2),
    ("d8_vol_SetPrivateData", 5),
    ("d8_vol_GetPrivateData", 4),
    ("d8_vol_FreePrivateData", 2),
    ("d8_vol_GetContainer", 3),
    ("d8_vol_GetDesc", 2),
    ("d8_vol_LockBox", 4),
    ("d8_vol_UnlockBox", 1),
    ("d8_base_QueryInterface", 3),
    ("d8_base_AddRef", 1),
    ("d8_base_Release", 1),
    ("d8_base_GetDevice", 2),
    ("d8_base_SetPrivateData", 5),
    ("d8_base_GetPrivateData", 4),
    ("d8_base_FreePrivateData", 2),
    ("d8_base_SetPriority", 2),
    ("d8_base_GetPriority", 1),
    ("d8_base_PreLoad", 1),
    ("d8_base_GetType", 1),
    ("d8_base_SetLOD", 2),
    ("d8_base_GetLOD", 1),
    ("d8_base_GetLevelCount", 1),
    # generic COM no-op thunks with exact stdcall arities
    ("com_nop0", 0), ("com_nop1", 1), ("com_nop2", 2), ("com_nop3", 3), ("com_nop4", 4),
    ("com_nop5", 5), ("com_nop6", 6), ("com_nop7", 7), ("com_nop8", 8), ("com_nop9", 9),
    ("com_nop10", 10),
    # DxDiag provider/container COM shims (systemdetection DirectX detection fallback)
    ("dxx_QueryInterface", 3), ("dxx_AddRef", 1), ("dxx_Release", 1),
    ("dxx_InitProvider", 2), ("dxx_GetRoot", 2), ("dxx_GetChild", 3), ("dxx_GetProp", 3),
    # WASAPI (MMDeviceEnumerator) COM shims: slots of the session-manager/session-control/volume/client vtables
    ("ws_WsaQI", 3),
    ("ws_WsaAddRef", 1),
    ("ws_WsaRelease", 1),
    ("ws_WsaEnumAudioEndpoints", 4),
    ("ws_WsaGetDefaultEndpoint", 4),
    ("ws_WsaGetDevice", 3),
    ("ws_WsaRegisterEndpoint", 2),
    ("ws_WsaUnregisterEndpoint", 2),
    ("ws_WsaGetCount", 2),
    ("ws_WsaItem", 3),
    ("ws_WsaActivate", 5),
    ("ws_WsaOpenPropStore", 3),
    ("ws_WsaGetId", 2),
    ("ws_WsaGetState", 2),
    ("ws_WsaGetSessionControl", 4),
    ("ws_WsaGetSimpleVolume", 4),
    ("ws_WsaGetDisplayName", 2),
    ("ws_WsaSetDisplayName", 3),
    ("ws_WsaSetIconPath", 3),
    ("ws_WsaGetIconPath", 2),
    ("ws_WsaGetGroupingParam", 2),
    ("ws_WsaSetGroupingParam", 3),
    ("ws_WsaRegisterSession", 2),
    ("ws_WsaUnregisterSession", 2),
    ("ws_WsaGetMasterVolume", 2),
    ("ws_WsaSetMasterVolume", 3),
    ("ws_WsaGetMute", 2),
    ("ws_WsaSetMute", 3),
    ("ws_WsaClientInit", 7),
    ("ws_WsaGetBufferSize", 2),
    ("ws_WsaGetStreamLatency", 2),
    ("ws_WsaGetCurrentPadding", 2),
    ("ws_WsaIsFormatSupported", 4),
    ("ws_WsaGetMixFormat", 2),
    ("ws_WsaGetDevicePeriod", 3),
    ("ws_WsaStart", 1),
    ("ws_WsaStop", 1),
    ("ws_WsaReset", 1),
    ("ws_WsaSetEventHandle", 2),
    ("ws_WsaGetService", 3),
    ("ws_WsaGetBuffer", 3),
    ("ws_WsaReleaseBuffer", 3),
    ("ws_WsaPropGetCount", 2),
    ("ws_WsaGetAt", 3),
    ("ws_WsaGetValue", 3),
    ("ws_WsaSetValue", 3),
    ("ws_WsaCommit", 1),
    # XAudio2 2.7 COM shims (IXAudio2 / IXAudio2Voice / IXAudio2SourceVoice); arities incl. `this`
    ("xa_XaQI", 3), ("xa_XaAddRef", 1), ("xa_XaRelease", 1),
    ("xa_XaGetDeviceCount", 2), ("xa_XaGetDeviceDetails", 3), ("xa_XaInitialize", 3),
    ("xa_XaRegisterForCallbacks", 2), ("xa_XaUnregisterForCallbacks", 2),
    ("xa_XaCreateSourceVoice", 8), ("xa_XaCreateSubmixVoice", 8), ("xa_XaCreateMasteringVoice", 7),
    ("xa_XaStartEngine", 1), ("xa_XaStopEngine", 1), ("xa_XaCommitChanges", 2),
    ("xa_XaGetPerformanceData", 2), ("xa_XaSetDebugConfiguration", 3),
    ("xa_XaGetVoiceDetails", 2), ("xa_XaSetOutputVoices", 2), ("xa_XaSetEffectChain", 2),
    ("xa_XaEnableEffect", 3), ("xa_XaDisableEffect", 3), ("xa_XaGetEffectState", 3),
    ("xa_XaSetEffectParameters", 5), ("xa_XaGetEffectParameters", 4),
    ("xa_XaSetFilterParameters", 3), ("xa_XaGetFilterParameters", 2),
    ("xa_XaSetOutputFilterParameters", 4), ("xa_XaGetOutputFilterParameters", 3),
    ("xa_XaSetVolume", 3), ("xa_XaGetVolume", 2),
    ("xa_XaSetChannelVolumes", 4), ("xa_XaGetChannelVolumes", 3),
    ("xa_XaSetOutputMatrix", 6), ("xa_XaGetOutputMatrix", 5), ("xa_XaDestroyVoice", 1),
    ("xa_XaSourceStart", 3), ("xa_XaSourceStop", 3), ("xa_XaSubmitSourceBuffer", 3),
    ("xa_XaFlushSourceBuffers", 1), ("xa_XaDiscontinuity", 1), ("xa_XaExitLoop", 2),
    ("xa_XaSourceGetState", 2), ("xa_XaSetFrequencyRatio", 3), ("xa_XaGetFrequencyRatio", 2),
    ("xa_XaSetSourceSampleRate", 2),
    # ID3DXBuffer and ID3DXConstantTable (d3dx9_compile.c), counts with `this`
    ("dx_obj_QueryInterface", 3), ("dx_obj_AddRef", 1), ("dx_obj_Release", 1), ("dx_obj_GetBufferPointer", 1), ("dx_obj_GetBufferSize", 1),
    ("dx_ct_GetDesc", 2), ("dx_ct_GetConstantDesc", 4), ("dx_ct_GetSamplerIndex", 2), ("dx_ct_GetConstant", 3), ("dx_ct_GetConstantByName", 3),
    ("dx_ct_SetDefaults", 2), ("dx_ct_SetValue", 5), ("dx_ct_SetFloat", 4), ("dx_ct_SetFloatArray", 5), ("dx_ct_SetVector", 4),
    ("dx_ct_SetVectorArray", 5), ("dx_ct_other4", 4), ("dx_ct_other5", 5),
]

# d3d8 EXTRA arities already include `this` (generated from d3d8_ifaces.json + 1); other EXTRA already include all args.
EXTRA = list(EXTRA)


DATA_IMPORT_NAMES = {"__p___argv", "__p___argc", "__argv", "__argc", "_acmdln", "_pgmptr", "_wcmdln", "_wenviron",
                     "__wargv", "_environ", "_fmode", "_commode", "_wpgmptr", "_adjust_fdiv", "_HUGE", "?_BADOFF@std@@3_JB"}


def prot_of(perm):
    m = {"r": 4, "w": 2, "x": 1}
    p = 0
    for c in perm:
        if c in m:
            p |= m[c]
    return p


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--image", action="append", required=True, help="id=path")
    ap.add_argument("--load-base", action="append", default=[], help="id=0xaddr")
    ap.add_argument("--funclist", action="append", default=[], help="id=path (lifted function starts)")
    ap.add_argument("--out", required=True)
    ap.add_argument("--arity", action="append", default=[], help="id=tsv derived arities")
    ap.add_argument("--gen", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "gen"))
    a = ap.parse_args()

    bases = dict(x.split("=", 1) for x in a.load_base)
    der = {}
    for spec in a.arity:
        iid, path = spec.split("=", 1)
        if os.path.exists(path):
            der[iid] = {int(k, 16): int(v) for k, v in (l.split() for l in open(path) if l.strip())}
    flists = dict(x.split("=", 1) for x in a.funclist)
    shims = w32_shims.SHIMS if w32_shims else {}

    imgs = []
    for spec in a.image:
        iid, path = spec.split("=", 1)
        pe = PE(path, int(bases[iid], 16) if iid in bases else None)
        starts = []
        if iid in flists and os.path.exists(flists[iid]):
            starts = [int(l.split()[0], 16) for l in open(flists[iid]) if l.strip()]
        code = b"".join(pe.code_bytes(lo, hi - lo) for lo, hi in pe.code_ranges)
        imps = []
        for imp in pe.imports:
            # data imports are the CRT data symbols read directly; every other IAT slot is a function (the engine
            # also calls via `mov reg,[iat]; call reg`, so "no ff 15 site" alone misclassifies functions as data)
            imp["is_data"] = ((imp["name"] or "") in DATA_IMPORT_NAMES
                              and (bytes([0xFF, 0x15]) + (pe.base + imp["iat"]).to_bytes(4, "little")) not in code)
            key = (imp["dll"].lower(), (imp["name"] or f"#{imp['ordinal']}").lower())
            fn, arity = shims.get(key, ("0", -1))
            if arity < 0:
                arity = der.get(iid, {}).get(imp["iat"], 0)
            imps.append((imp, fn, arity))
        imgs.append((iid, pe, starts, imps))

    # shim exports not imported by any image still need guest thunks so GetProcAddress can resolve them
    # (e.g. systemdetection locates FlsAlloc/FlsGetValue dynamically from KERNEL32.DLL)
    import_keys = set()
    for iid, pe, starts, imps in imgs:
        for imp, fn, arity in imps:
            import_keys.add((imp["dll"].lower(), (imp["name"] or f"#{imp['ordinal']}").lower()))
    all_shims = sorted(shims.items(), key=lambda kv: kv[0])
    extra_shims = []
    for (dll, name), (fn, arity) in all_shims:
        if (dll, name) in import_keys or fn == "0":
            continue
        extra_shims.append((dll, name, fn, arity))
    # image-import shim exports also searchable by GetProcAddress
    import_exports = []
    for iid, pe, starts, imps in imgs:
        for imp, fn, arity in imps:
            if fn != "0":
                import_exports.append((imp["dll"], imp["name"], None))

    os.makedirs(a.gen, exist_ok=True)
    shim_c = os.path.join(a.gen, "w32_shims_table.c")

    with open(a.out, "w") as f:
        w = f.write
        w("/* GENERATED by gen_img32.py - do not edit. */\n")
        w('#include <stdint.h>\n#include "w32.h"\n\n')
        w(f"const int w32_image_count = {len(imgs)};\n\n")

        for iid, pe, starts, imps in imgs:
            w(f"/* ---- image {iid}: {os.path.basename(pe.path)} ---- */\n")
            w(f"static const w32_section sec_{iid}[] = {{\n")
            for s in pe.sections:
                perm = prot_of(s["perm"])
                if s["name"] == ".rsrc":
                    perm |= 2          # the engine patches resource data (see DEVLOG 2026-12-18)
                w(f'    {{ {s["rva"]:#x}u, {max(s["vsize"],0):#x}u, {s["ptr"]:#x}u, {s["raw"]:#x}u, '
                  f'{perm} }},\n')
            w("};\n")
            w(f"static const w32_import imp_{iid}[] = {{\n")
            for imp, fn, arity in imps:
                w(f'    {{ "{imp["dll"]}", {chr(34) + imp["name"] + chr(34) if imp["name"] else "0"}, '
                  f'{imp["iat"]:#x}u, {imp["ordinal"] or 0}, {arity} | ({1048576 if imp.get("is_data") else 0}) }},\n')
            w("};\n")
            w(f"static const w32_export exp_{iid}[] = {{\n")
            for e in pe.exports:
                w(f'    {{ {chr(34) + e["name"] + chr(34) if e["name"] else "0"}, {e["rva"]:#x}u, {e["ordinal"]} }},\n')
            w("};\n")
            if starts:
                w("".join(f"extern int32_t f_{iid}_{s:x}(void);\n" for s in starts))
                w(f"static const w32_lifted_entry lift_{iid}[] = {{\n")
                for s in starts:
                    w(f"    {{ {s:#x}u, (int32_t (*)(void))f_{iid}_{s:x} }},\n")
                w("    { 0, 0 }\n};\n")
            if iid == "exe":
                rep = {e["name"]: e["rva"] for e in pe.exports if e["name"]}
                for n in ("out", "dout", "fout"):
                    w(f"const uint32_t w32_report_{n}_rva = {rep.get(n, 0):#x}u;\n")
                w("\n")
            tcbs = pe.tls_callbacks
            w(f"static const uint32_t tls_{iid}[] = {{ " + ", ".join(f"{c:#x}u" for c in tcbs) + " };\n")
            w(f"extern int32_t f_{iid}_{pe.entry:x}(void);\n")
            w(f"static int32_t e_{iid}(void) {{ return f_{iid}_{pe.entry:x}(); }}\n\n")

        w("const w32_image w32_images[] = {\n")
        for iid, pe, starts, imps in imgs:
            w(f'  {{ "{iid}", "{os.path.basename(pe.path)}", {pe.pref_base:#x}u, {pe.base:#x}u, '
              f'{pe.image_size:#x}u, {pe.reloc_rva:#x}u, {pe.reloc_size:#x}u, '
              f'{pe.entry:#x}u,\n    sec_{iid}, {len(pe.sections)}, imp_{iid}, {len(imps)}, exp_{iid}, '
              f'{len(pe.exports)},\n    ' + (f"lift_{iid}, {len(starts)}" if starts else "0, 0") +
              f', tls_{iid}, {len(pe.tls_callbacks)}, e_{iid} }},\n')
        w("};\n\n")
        w("int32_t f_entry(void) { return w32_images[0].entry_fn(); }\n")

    # COM slot header for d3d9.c
    hdr = os.path.join(a.gen, "d9_slots.h")
    with open(hdr, "w") as f:
        f.write("/* GENERATED by gen_img32.py - extra stub slot indices */\n")
        for i, (name, ar) in enumerate(EXTRA):
            key = ("D8_" + name[3:]) if name.startswith("d8_") else name[3:]
            f.write(f"#define X_{key.upper()} {i}\n")
        f.write(f"#define X_COUNT {len(EXTRA)}\n")

    with open(shim_c + ".flat", "w") as f: pass

    with open(shim_c, "w") as f:
        w = f.write
        w("/* GENERATED by gen_img32.py - import trampoline table - do not edit. */\n")
        w('#include <stdint.h>\n#include "w32.h"\n\n')
        w("int32_t w32_import_call(int idx);\n")
        total = sum(len(im[3]) for im in imgs)
        alln = total + len(EXTRA) + len(extra_shims)
        for i in range(alln):
            w(f"static int32_t thunk_{i}(void);\n")
        for i in range(alln):
            w(f"static __attribute__((noinline)) int32_t thunk_{i}(void) {{ return w32_import_call({i}); }}\n")
        w(f"\nuintptr_t w32_thunk_tab[{alln * 2}];\n")
        w("void w32_thunks_init(void) {\n")
        for i in range(alln):
            w(f"    w32_thunk_tab[{2*i}] = {0x70000000 + 16 * i:#x}u;")
            w(f" w32_thunk_tab[{2*i+1}] = (uintptr_t)&thunk_{i};\n")
        w("}\n")
        w(f"const int w32_thunk_count = {alln};\n")
        w(f"const int w32_extra_base = {total};\n\n")
        for name in sorted({fn for im in imgs for (_, fn, _a) in im[3] if fn != "0"}):
            w(f"extern int32_t {name}();\n")
        for name, ar in EXTRA:
            w(f"extern int32_t {name}();\n")
        for dll, name, fn, ar in extra_shims:
            w(f"extern int32_t {fn}();\n")
        w("w32_shim_fn w32_shim_table[] = {\n")
        for iid, pe, starts, imps in imgs:
            for imp, fn, arity in imps:
                w(f'    {"w32_missing_import" if fn == "0" else fn},\n')
        for name, ar in EXTRA:
            w(f"    (w32_shim_fn){name},\n")
        for dll, name, fn, ar in extra_shims:
            w(f"    (w32_shim_fn){fn},\n")
        w("};\n")
        w("const int16_t w32_import_arity[] = {\n")
        for iid, pe, starts, imps in imgs:
            for imp, fn, arity in imps:
                w(f'    {arity},\n')
        for name, ar in EXTRA:
            w(f"    {ar},\n")   # the trampoline already pops the return slot; arity counts args without `this`
        for dll, name, fn, ar in extra_shims:
            w(f"    {ar},\n")
        w("};\n")
        w(f"const int w32_shim_count = {alln};\n")
        w("\n/* dynamic GetProcAddress lookup across every shimmed export */\n")
        w("static const struct { const char *dll, *name; int idx; } shim_exports[] = {\n")
        k = 0
        for iid, pe, starts, imps in imgs:
            for imp, fn, arity in imps:
                if fn != "0":
                    nm = imp["name"] if imp["name"] else f"#{imp['ordinal']}"
                    w(f'    {{ "{imp["dll"]}", "{nm}", {k} }},\n')
                k += 1
        for j, (dll, name, fn, ar) in enumerate(extra_shims):
            w(f'    {{ "{dll}", "{name}", {total + len(EXTRA) + j} }},\n')
        w("    { 0, 0, -1 }\n};\n")
        w("""#include <string.h>
#include <strings.h>
static int mod_eq(const char *a, const char *b) {
    const char *sa = strrchr(a, '\\\\'); if (sa) a = sa + 1;
    const char *sb = strrchr(b, '\\\\'); if (sb) b = sb + 1;
    char aa[64], bb[64];
    strncpy(aa, a, 63); aa[63] = 0;
    strncpy(bb, b, 63); bb[63] = 0;
    char *d;
    if ((d = strrchr(aa, '.')) && !strcasecmp(d, ".dll")) *d = 0;
    if ((d = strrchr(bb, '.')) && !strcasecmp(d, ".dll")) *d = 0;
    return !strcasecmp(aa, bb);
}
uint32_t w32_find_shim_export(const char *dll, const char *name) {
    if (!name || !*name) return 0;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; shim_exports[i].idx >= 0; i++) {
            if (dll && *dll && !mod_eq(shim_exports[i].dll, dll)) continue;
            int eq = pass == 0 ? strcmp(shim_exports[i].name, name) == 0
                               : strcasecmp(shim_exports[i].name, name) == 0;
            if (eq) return W32_STUB_BASE + W32_STUB_STRIDE * (uint32_t)shim_exports[i].idx;
        }
        if (!dll || !*dll) break;
    }
    return 0;
}
""")

    with open(os.path.join(a.gen, "w32_flat.c"), "w") as f:
        f.write('#include "w32.h"\n')
        w2 = f.write
        w2("static const w32_import w32_flat_imports[] = {\n")
        for iid, pe, starts, imps in imgs:
            for imp, fn, arity in imps:
                nm = chr(34) + imp["name"] + chr(34) if imp["name"] else "0"
                w2(f'    {{ "{imp["dll"]}", {nm}, {imp["iat"]:#x}u, 0, 0 }},\n')
        for name, ar in EXTRA:
            w2(f'    {{ "extra", "{name}", 0, 0, 0 }},\n')
        for dll, name, fn, ar in extra_shims:
            w2(f'    {{ "{dll}", "{name}", 0, 0, 0 }},\n')
        w2('    { "?", 0, 0, 0, 0 }\n};\n')
        w2("const w32_import *w32_flat_table(void) { return w32_flat_imports; }\n")

    total = sum(len(im[3]) for im in imgs)
    print(f"{a.out}: {len(imgs)} images, {total} imports, "
          f"{sum(len(im[2]) for im in imgs)} lifted functions")
    print(f"{shim_c}: {total} trampolines")


if __name__ == "__main__":
    main()
