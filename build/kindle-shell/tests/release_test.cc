// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "content/shell/browser/release.h"

#include <cassert>

int main() {
  using content::FindRelease;
  using content::ParseVersion;
  assert(*ParseVersion("0.1.10") > *ParseVersion("0.1.9"));
  assert(*ParseVersion("1.0.0") > *ParseVersion("0.9.9"));
  assert(*ParseVersion("0.1.10") == *ParseVersion("0.1.10"));
  for (const char* bad : {"", "1", "1.2", "1.2.", "1.2.3.4", "1.2.3-rc1",
                          "v1.2.3", "1..3", "1.-2.3", "1.2.99999999999"}) {
    assert(!ParseVersion(bad));
  }

  const std::string kobo(64, 'a');
  const std::string kindle(64, 'b');
  const std::string sums = kobo + "  kobrowser-kobo-0.1.11.zip\n" + kindle +
                           "  kobrowser-kindle-0.1.11.zip\n";
  const auto release = FindRelease(sums, "kindle");
  assert(release && release->version == "0.1.11");
  assert(release->file == "kobrowser-kindle-0.1.11.zip");
  assert(release->sha256 == kindle);
  assert(FindRelease(sums, "kobo")->sha256 == kobo);
  // The last line may lack its newline.
  assert(FindRelease(sums.substr(0, sums.size() - 1), "kindle"));

  assert(!FindRelease("", "kobo"));
  assert(!FindRelease("<html>Sign in to this Wi-Fi network</html>\n", "kobo"));
  assert(!FindRelease(sums, "other"));
  assert(!FindRelease(kobo.substr(1) + "  kobrowser-kobo-0.1.11.zip\n", "kobo"));
  assert(!FindRelease(std::string(64, 'x') + "  kobrowser-kobo-0.1.11.zip", "kobo"));
  assert(!FindRelease(kobo + "  kobrowser-kobo-../../x.zip\n", "kobo"));
}
