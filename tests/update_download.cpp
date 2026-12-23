// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Run by the GitHub build on macOS and Windows: downloads a released installer the way the update note in
// the footer does (same code), and checks that it arrived whole.
//   aafugo_update_test <release asset URL> <folder>

#include <cstdlib>
#include "../src/ext/update.h"

#include <chrono>
#include <cstdio>
#include <thread>

namespace aafugo {
void updateSetAssetForTest(const std::string &url);
}

using namespace aafugo;

// usage: aafugo_update_test <installer url> <folder> [minimum bytes]
// Downloads the installer with the update code and checks that a real file arrived.
int main(int argc, char **argv) {
  if (argc < 3) {
    fprintf(stderr, "usage: aafugo_update_test <url> <folder>\n");
    return 2;
  }
  setUpdateFolder(argv[2]);
  updateSetAssetForTest(argv[1]);
  updateDownloadStart(false);
  Download d;
  for (int i = 0; i < 1800 && (d = updateDownload()).state == DownloadState::kRunning; i++)
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  if (d.state != DownloadState::kDone) {
    fprintf(stderr, "download failed (state %d): %s\n", (int)d.state, d.error.c_str());
    return 1;
  }
  FILE *f = fopen(d.path.c_str(), "rb");
  long size = -1;
  if (f) {
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fclose(f);
  }
  printf("downloaded %s (%ld bytes)\n", d.path.c_str(), size);
  // an installer, not an error page. AAFugo's installers are small (the 0.1.0 .dmg is ~410 KB),
  // so the floor is 200 KB unless a third argument sets it; GitHub's error pages are a few KB.
  // (2026-11-28, commit c9f709a: the floor was 500 KB before, more than the 0.1.0 installer itself.)
  long long floorBytes = argc > 3 ? std::atoll(argv[3]) : 200000;
  return size > floorBytes ? 0 : 1;
}
