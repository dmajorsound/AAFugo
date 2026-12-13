// AAFUGO - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The export window (see export_dialog.h). The layout lives in aafugo.rc; on Mac and Linux,
// SWELL (the Windows-like layer REAPER provides there) builds the same window from
// aafugo.rc_mac_dlg. All text going in and out is UTF-8; on Windows it is converted to the
// wide-character form the system wants, so folder names with umlauts work everywhere.

#include "export_dialog.h"

#include <vector>

#include "resource.h"

#ifdef _WIN32
#include <shobjidl.h>
#else
#include "swell-dlggen.h"

#include "aafugo.rc_mac_dlg"

// SWELL keeps a window's user data under the older names; they hold a full pointer there.
#define GetWindowLongPtr GetWindowLong
#define SetWindowLongPtr SetWindowLong
#define GWLP_USERDATA GWL_USERDATA
#endif

namespace aafugo {

namespace {

// ---------------------------------------------------------------- text in and out

#ifdef _WIN32
// UTF-8 -> UTF-16 and back, for the wide-character Windows calls.
std::wstring wide(const std::string &s) {
  int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, NULL, 0);
  std::vector<wchar_t> w((size_t)(n > 0 ? n : 1), 0);
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
  return w.data();
}

std::string utf8(const wchar_t *w) {
  int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
  std::vector<char> s((size_t)(n > 0 ? n : 1), 0);
  WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, NULL, NULL);
  return s.data();
}
#endif

// Sets the text of a control.
void setText(HWND dlg, int id, const std::string &s) {
#ifdef _WIN32
  SetDlgItemTextW(dlg, id, wide(s).c_str());
#else
  SetDlgItemText(dlg, id, s.c_str());
#endif
}

// Reads the text of a control.
std::string getText(HWND dlg, int id) {
#ifdef _WIN32
  std::vector<wchar_t> b(4096, 0);
  GetDlgItemTextW(dlg, id, b.data(), (int)b.size());
  return utf8(b.data());
#else
  std::vector<char> b(4096, 0);
  GetDlgItemText(dlg, id, b.data(), (int)b.size());
  return b.data();
#endif
}

// Shows a short message over the window.
void tell(HWND dlg, const std::string &msg) {
#ifdef _WIN32
  MessageBoxW(dlg, wide(msg).c_str(), L"AAFUGO", MB_OK);
#else
  MessageBox(dlg, msg.c_str(), "AAFUGO", MB_OK);
#endif
}

// Removes spaces at both ends (a name pasted from elsewhere often brings some along).
std::string trim(std::string s) {
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
  size_t a = 0;
  while (a < s.size() && (s[a] == ' ' || s[a] == '\t')) a++;
  return s.substr(a);
}

// ---------------------------------------------------------------- the folder picker

// Lets the user pick a folder, starting at `start`. Returns false when they cancel.
bool pickFolder(HWND dlg, const std::string &start, std::string *out) {
#ifdef _WIN32
  // The modern Windows folder picker (the file dialog in folder mode).
  IFileOpenDialog *fd = nullptr;
  if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fd)))) return false;
  DWORD opts = 0;
  fd->GetOptions(&opts);
  fd->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
  fd->SetTitle(L"Export folder");
  IShellItem *startItem = nullptr;
  if (!start.empty() && SUCCEEDED(SHCreateItemFromParsingName(wide(start).c_str(), NULL, IID_PPV_ARGS(&startItem)))) {
    fd->SetFolder(startItem);
    startItem->Release();
  }
  bool ok = false;
  if (SUCCEEDED(fd->Show(dlg))) {
    IShellItem *item = nullptr;
    if (SUCCEEDED(fd->GetResult(&item))) {
      PWSTR p = nullptr;
      if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
        *out = utf8(p);
        CoTaskMemFree(p);
        ok = true;
      }
      item->Release();
    }
  }
  fd->Release();
  return ok;
#else
  // SWELL's folder picker: the system's own on the Mac, a GTK one on Linux.
  std::vector<char> b(4096, 0);
  if (!BrowseForDirectory("Export folder", start.c_str(), b.data(), (int)b.size())) return false;
  *out = b.data();
  return !out->empty();
#endif
}

// ---------------------------------------------------------------- the window

// Writes the line at the bottom that says what will be written where, so the user sees the
// result of every choice before clicking Export.
void updateSummary(HWND dlg, const ExportChoice &c) {
  std::string name = trim(getText(dlg, IDC_NAME));
  if (name.empty()) name = "...";
  bool linked = c.isAaf && IsDlgButtonChecked(dlg, IDC_LINKED);
  bool guide = c.isAaf && IsDlgButtonChecked(dlg, IDC_GUIDE);
  bool video = c.hasVideo && IsDlgButtonChecked(dlg, IDC_VIDEO);
  std::vector<std::string> parts = {name + c.extension};
  if (linked) parts.push_back("the folder \"" + name + " Audio Files\"");
  if (guide) parts.push_back(name + "_Guide.wav");
  if (video) parts.push_back("a copy of the video");
  std::string t = "Writes ";
  for (size_t i = 0; i < parts.size(); i++) t += (i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ") + parts[i];
  t += " into this folder.";
  setText(dlg, IDC_SUMMARY, t);
}

// Fills the window from the choices: texts, buttons, and what is greyed out.
void fill(HWND dlg, const ExportChoice &c) {
  setText(dlg, IDC_FORMAT, c.formatLabel);
  setText(dlg, IDC_FOLDER, c.folder);
  setText(dlg, IDC_NAME, c.name);
  setText(dlg, IDC_EXT, c.extension);

  // Embedded or linked: AAF only. DAWproject always carries its audio inside.
  CheckDlgButton(dlg, IDC_EMBED, c.isAaf && c.linked ? BST_UNCHECKED : BST_CHECKED);
  CheckDlgButton(dlg, IDC_LINKED, c.isAaf && c.linked ? BST_CHECKED : BST_UNCHECKED);
  for (int id : {IDC_EMBED, IDC_LINKED, IDC_AUDIOLABEL}) EnableWindow(GetDlgItem(dlg, id), c.isAaf);
  if (!c.isAaf) setText(dlg, IDC_EMBED, "Embedded (DAWproject always carries its audio)");

  // The video: only when there is one, with its name and size underneath.
  CheckDlgButton(dlg, IDC_VIDEO, c.hasVideo && c.copyVideo ? BST_CHECKED : BST_UNCHECKED);
  EnableWindow(GetDlgItem(dlg, IDC_VIDEO), c.hasVideo);
  setText(dlg, IDC_VIDEOINFO, c.hasVideo ? c.videoInfo : "There is no video in this session.");

  // The guide mix: AAF only (it becomes the top track of the AAF).
  CheckDlgButton(dlg, IDC_GUIDE, c.isAaf && c.guide ? BST_CHECKED : BST_UNCHECKED);
  for (int id : {IDC_GUIDE, IDC_GUIDELABEL}) EnableWindow(GetDlgItem(dlg, id), c.isAaf);
  if (!c.hasVideo) setText(dlg, IDC_GUIDE, "Stereo guide mix on top, as long as the project");
  updateSummary(dlg, c);
}

// Reads the choices back and checks them. Returns false (after telling the user why) when the
// folder is empty or the file name can't be used as one.
bool readBack(HWND dlg, ExportChoice &c) {
  std::string folder = trim(getText(dlg, IDC_FOLDER));
  std::string name = trim(getText(dlg, IDC_NAME));

  // A name typed with its extension is fine: the extension is taken off again.
  if (name.size() > c.extension.size() &&
      name.compare(name.size() - c.extension.size(), c.extension.size(), c.extension) == 0)
    name.erase(name.size() - c.extension.size());

  if (folder.empty()) {
    tell(dlg, "Choose a folder for the export.");
    return false;
  }
  if (name.empty()) {
    tell(dlg, "Type a file name for the export.");
    return false;
  }
  // These characters are not allowed in file names on Windows, and "/" and ":" not on the Mac.
  if (name.find_first_of("/\\:*?\"<>|") != std::string::npos || name[0] == '.') {
    tell(dlg, "The file name can't contain / \\ : * ? \" < > | or start with a dot.");
    return false;
  }
  c.folder = folder;
  c.name = name;
  c.linked = c.isAaf && IsDlgButtonChecked(dlg, IDC_LINKED);
  c.copyVideo = c.hasVideo && IsDlgButtonChecked(dlg, IDC_VIDEO);
  if (c.isAaf) c.guide = IsDlgButtonChecked(dlg, IDC_GUIDE) != 0;
  return true;
}

// The window's message handler. The choices travel in through lParam at the start and are kept
// in the window's user data.
INT_PTR CALLBACK dialogProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
  ExportChoice *c = (ExportChoice *)GetWindowLongPtr(dlg, GWLP_USERDATA);
  switch (msg) {
    case WM_INITDIALOG:
      SetWindowLongPtr(dlg, GWLP_USERDATA, lParam);
      fill(dlg, *(ExportChoice *)lParam);
      SetFocus(GetDlgItem(dlg, IDC_NAME));
      return 0;  // the focus is set by hand

    case WM_COMMAND:
      if (!c) break;
      switch (LOWORD(wParam)) {
        case IDC_BROWSE: {
          std::string picked;
          if (pickFolder(dlg, trim(getText(dlg, IDC_FOLDER)), &picked)) setText(dlg, IDC_FOLDER, picked);
          return 1;
        }
        case IDC_NAME:
          if (HIWORD(wParam) == EN_CHANGE) updateSummary(dlg, *c);
          return 1;
        case IDC_EMBED:
        case IDC_LINKED:
        case IDC_VIDEO:
        case IDC_GUIDE:
          updateSummary(dlg, *c);
          return 1;
        case IDOK:
          if (readBack(dlg, *c)) EndDialog(dlg, 1);
          return 1;
        case IDCANCEL:
          EndDialog(dlg, 0);
          return 1;
      }
      break;

    case WM_CLOSE:
      EndDialog(dlg, 0);
      return 1;
  }
  return 0;
}

}  // namespace

bool runExportDialog(HINSTANCE module, HWND parent, ExportChoice &c) {
#ifdef _WIN32
  return DialogBoxParamW(module, MAKEINTRESOURCEW(IDD_EXPORT), parent, dialogProc, (LPARAM)&c) == 1;
#else
  return DialogBoxParam(module, MAKEINTRESOURCE(IDD_EXPORT), parent, dialogProc, (LPARAM)&c) == 1;
#endif
}

}  // namespace aafugo
