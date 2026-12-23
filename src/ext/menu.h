// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Menus with UTF-8 text, for the Extensions menu and the small menus in the footer of the windows.
//
// Why a file of its own (2026-12-23, code cleanup asked for by Bernd): the same ten lines that fill in a menu item
// stood in the code eight times, and only the footer's copy showed "●" and "…" correctly on Windows.

#pragma once

#include "platform.h"

#include <string>

namespace aafugo {

// Adds something at the end of a menu: an item (greyed out when not `enabled`), a separator, or a submenu.
void addMenuItem(HMENU menu, int id, const std::string &text, bool enabled = true);
void addMenuSeparator(HMENU menu);
void addSubmenu(HMENU menu, const std::string &text, HMENU submenu);

// Finds the submenu with exactly this name, or makes an empty one at the top of the menu.
HMENU findOrAddSubmenu(HMENU menu, const std::string &name);

// The position of a submenu in the menu, or -1 when it is not there.
int findSubmenu(HMENU menu, HMENU submenu);

// Changes the text of the item at a position.
void setMenuText(HMENU menu, int position, const std::string &text);

// Shows a popup menu at a place on the screen, waits for the choice and destroys the menu. Returns the id of the item
// chosen, or 0.
int chooseFromMenu(HMENU menu, POINT screen, HWND window);

}  // namespace aafugo
