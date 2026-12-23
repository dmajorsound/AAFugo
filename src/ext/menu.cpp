// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Menus with UTF-8 text (see menu.h). Windows gets the text as UTF-16; SWELL takes UTF-8 as it is.

#include "menu.h"

#include <cstring>

#ifdef _WIN32
#include "../core/text.h"
#endif

namespace aafugo {
namespace {

// The menu functions of both systems under one name, with the kind of text they take.
#ifdef _WIN32
typedef MENUITEMINFOW ItemInfo;
typedef std::wstring ItemText;

ItemText itemText(const std::string &text) {
  return wide(text);
}
void insertItem(HMENU menu, int position, ItemInfo *info) {
  InsertMenuItemW(menu, (UINT)position, TRUE, info);
}
void changeItem(HMENU menu, int position, ItemInfo *info) {
  SetMenuItemInfoW(menu, (UINT)position, TRUE, info);
}
bool readItem(HMENU menu, int position, ItemInfo *info) {
  return GetMenuItemInfoW(menu, (UINT)position, TRUE, info) != 0;
}
#else
typedef MENUITEMINFO ItemInfo;
typedef std::string ItemText;

ItemText itemText(const std::string &text) {
  return text;
}
void insertItem(HMENU menu, int position, ItemInfo *info) {
  InsertMenuItem(menu, position, TRUE, info);
}
void changeItem(HMENU menu, int position, ItemInfo *info) {
  SetMenuItemInfo(menu, position, TRUE, info);
}
bool readItem(HMENU menu, int position, ItemInfo *info) {
  return GetMenuItemInfo(menu, position, TRUE, info) != 0;
}
#endif

// The description of a text item; `fields` says which of its fields count.
ItemInfo itemInfo(UINT fields) {
  ItemInfo info;
  memset(&info, 0, sizeof(info));
  info.cbSize = sizeof(info);
  info.fMask = fields;
  info.fType = MFT_STRING;
  return info;
}

void insertSubmenu(HMENU menu, int position, const std::string &text, HMENU submenu) {
  ItemText t = itemText(text);
  ItemInfo info = itemInfo(MIIM_TYPE | MIIM_SUBMENU);
  info.hSubMenu = submenu;
  info.dwTypeData = &t[0];
  insertItem(menu, position, &info);
}

// True when the item at a position has exactly this text.
bool hasText(HMENU menu, int position, const std::string &text) {
  ItemText buffer(256, 0);
  ItemInfo info = itemInfo(MIIM_TYPE);
  info.dwTypeData = &buffer[0];
  info.cch = (int)buffer.size() - 1;
  return readItem(menu, position, &info) && !(info.fType & MFT_SEPARATOR) && itemText(text) == buffer.c_str();
}

}  // namespace

void addMenuItem(HMENU menu, int id, const std::string &text, bool enabled) {
  ItemText t = itemText(text);
  ItemInfo info = itemInfo(MIIM_TYPE | MIIM_ID | MIIM_STATE);
  info.wID = (UINT)id;
  info.fState = enabled ? MFS_ENABLED : MFS_GRAYED;
  info.dwTypeData = &t[0];
  insertItem(menu, GetMenuItemCount(menu), &info);
}

void addMenuSeparator(HMENU menu) {
  ItemInfo info = itemInfo(MIIM_TYPE);
  info.fType = MFT_SEPARATOR;
  insertItem(menu, GetMenuItemCount(menu), &info);
}

void addSubmenu(HMENU menu, const std::string &text, HMENU submenu) {
  insertSubmenu(menu, GetMenuItemCount(menu), text, submenu);
}

HMENU findOrAddSubmenu(HMENU menu, const std::string &name) {
  for (int i = 0; i < GetMenuItemCount(menu); i++) {
    HMENU submenu = GetSubMenu(menu, i);
    if (submenu && hasText(menu, i, name)) return submenu;
  }
  HMENU submenu = CreatePopupMenu();
  insertSubmenu(menu, 0, name, submenu);  // on top: the extensions' own entries come before third-party submenus
  return submenu;
}

int findSubmenu(HMENU menu, HMENU submenu) {
  for (int i = submenu ? GetMenuItemCount(menu) - 1 : -1; i >= 0; i--)
    if (GetSubMenu(menu, i) == submenu) return i;
  return -1;
}

void setMenuText(HMENU menu, int position, const std::string &text) {
  ItemText t = itemText(text);
  ItemInfo info = itemInfo(MIIM_TYPE);
  info.dwTypeData = &t[0];
  changeItem(menu, position, &info);
}

int chooseFromMenu(HMENU menu, POINT screen, HWND window) {
  int id = TrackPopupMenu(menu, TPM_NONOTIFY | TPM_RETURNCMD, screen.x, screen.y, 0, window, NULL);
  DestroyMenu(menu);
  return id;
}

}  // namespace aafugo
