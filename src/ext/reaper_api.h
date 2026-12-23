// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The functions of REAPER that AAFugo uses. Only the ones listed here are loaded, so an older REAPER without one of the
// others still works. main.cpp defines REAPERAPI_IMPLEMENT first, which puts the function pointers there.

#pragma once

#include "platform.h"

#define REAPERAPI_MINIMAL
#define REAPERAPI_WANT_plugin_register
#define REAPERAPI_WANT_AddExtensionsMainMenu
#define REAPERAPI_WANT_EnumProjects
#define REAPERAPI_WANT_Main_OnCommand
#define REAPERAPI_WANT_ShowMessageBox
#define REAPERAPI_WANT_CountTracks
#define REAPERAPI_WANT_GetTrack
#define REAPERAPI_WANT_CountTrackMediaItems
#define REAPERAPI_WANT_GetTrackMediaItem
#define REAPERAPI_WANT_GetActiveTake
#define REAPERAPI_WANT_GetMediaItemTake_Source
#define REAPERAPI_WANT_GetMediaSourceType
#define REAPERAPI_WANT_GetMediaSourceParent
#define REAPERAPI_WANT_InsertTrackAtIndex
#define REAPERAPI_WANT_GetSetMediaTrackInfo_String
#define REAPERAPI_WANT_MoveMediaItemToTrack
#define REAPERAPI_WANT_Undo_BeginBlock2
#define REAPERAPI_WANT_Undo_EndBlock2
#define REAPERAPI_WANT_UpdateArrange
#define REAPERAPI_WANT_PreventUIRefresh
#define REAPERAPI_WANT_TrackList_AdjustWindows
#define REAPERAPI_WANT_GetExtState
#define REAPERAPI_WANT_SetExtState
#define REAPERAPI_WANT_GetMainHwnd
#define REAPERAPI_WANT_CountMediaItems
#define REAPERAPI_WANT_GetMediaItem
#define REAPERAPI_WANT_IsMediaItemSelected
#define REAPERAPI_WANT_SetMediaItemSelected
#define REAPERAPI_WANT_GetMediaItemTakeInfo_Value
#define REAPERAPI_WANT_TakeFX_GetCount
#define REAPERAPI_WANT_GetTakeNumStretchMarkers
#define REAPERAPI_WANT_Main_SaveProjectEx
#define REAPERAPI_WANT_Undo_DoUndo2
#define REAPERAPI_WANT_GetSetProjectInfo
#define REAPERAPI_WANT_GetSetProjectInfo_String
#define REAPERAPI_WANT_GetMediaItemInfo_Value
#define REAPERAPI_WANT_GetProjectLength
#define REAPERAPI_WANT_GetProjExtState
#define REAPERAPI_WANT_SetProjExtState
#define REAPERAPI_WANT_GetMediaSourceFileName
#define REAPERAPI_WANT_GetThemeColor
#define REAPERAPI_WANT_GetResourcePath
#include "../../third_party/reaper-sdk/sdk/reaper_plugin.h"
#include "../../third_party/reaper-sdk/sdk/reaper_plugin_functions.h"
