// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Finds, downloads and unpacks new KOBrowser releases from GitHub. The files
// of a running browser can't be replaced, so this only prepares <app
// dir>/update/; run.sh (install_update) installs it before the next start:
//   update/new/      the unpacked release zip
//   update/ready     written last, once new/ is verified and complete
//   update/restart   run.sh starts the browser again when it exits

#ifndef CONTENT_SHELL_BROWSER_APP_UPDATER_H_
#define CONTENT_SHELL_BROWSER_APP_UPDATER_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "content/shell/browser/release.h"

namespace base {
class SequencedTaskRunner;
}

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace content {

class AppUpdater {
 public:
  enum class State {
    kIdle,
    kChecking,
    kUpToDate,
    kAvailable,
    kDownloading,
    kUnpacking,
    kReady,
  };

  struct Status {
    State state = State::kIdle;
    std::string installed;  // version
    std::string latest;     // version, from kAvailable on
    int percent = 0;        // while downloading, in steps of 10
    std::string error;      // why the last step failed
  };

  // |device| is "kobo" or "kindle". |on_change| runs when status() changes.
  AppUpdater(const base::FilePath& app_dir,
             std::string device,
             std::string installed_version,
             scoped_refptr<network::SharedURLLoaderFactory> network,
             base::RepeatingClosure on_change);
  ~AppUpdater();

  const Status& status() const { return status_; }

  // Each does nothing in a state it doesn't apply to.
  void Check();
  void Download();
  void Cancel();  // the check or download
  // Has run.sh install the update and start the browser again once it exits,
  // then runs |exit|.
  void Restart(base::OnceClosure exit);

 private:
  void SetState(State state, std::string error = std::string());
  void OnChecked(std::optional<std::string> sums);
  void OnFolderReady(bool enough_space);
  void OnProgress(uint64_t bytes);
  void OnDownloaded(base::FilePath zip);
  void OnUnpacked(bool ok);

  const base::FilePath dir_;  // <app dir>/update
  const std::string device_;
  const scoped_refptr<network::SharedURLLoaderFactory> network_;
  const base::RepeatingClosure on_change_;
  const scoped_refptr<base::SequencedTaskRunner> io_runner_;
  Status status_;
  Release release_;
  int64_t download_size_ = 0;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  base::WeakPtrFactory<AppUpdater> weak_factory_{this};
};

}  // namespace content

#endif  // CONTENT_SHELL_BROWSER_APP_UPDATER_H_
